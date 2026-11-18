"""Private full-frame OCR audit; known-item scores never imply full-region recall."""
import argparse
import hashlib
import html
import json
from pathlib import Path
import re
import time

from subtitle_quality import measure, local_path


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def tile_regions(width, height):
    """Cover the same entire input with overlapping quadrants, without shrinking it."""
    mx,my=width//2,height//2;ox,oy=max(1,width//24),max(1,height//24)
    return [(0,0,mx+ox,my+oy),(mx-ox,0,width,my+oy),
            (0,my-oy,mx+ox,height),(mx-ox,my-oy,width,height)]


def combine_passes(passes):
    """Retain conflicting text; deduplicate only identical text on the same pixels."""
    combined=[]
    for value in passes:
        if len(value['lines'])!=len(value['boxes']):raise ValueError('prediction_geometry_count')
        for text,box in zip(value['lines'],value['boxes']):
            x,y,w,h=box
            duplicate=False
            for old_text,old_box in combined:
                a,b,c,d=old_box
                intersection=max(0,min(x+w,a+c)-max(x,a))*max(0,min(y+h,b+d)-max(y,b))
                if text==old_text and intersection>=.8*max(w*h,c*d):duplicate=True;break
            if not duplicate:combined.append((text,box))
    combined.sort(key=lambda value:(value[1][1],value[1][0]))
    return {'status':'ok' if all(p['status']=='ok' for p in passes) else 'partial_pass_error',
            'lines':[value[0] for value in combined],'boxes':[value[1] for value in combined],
            'passes':passes}


def matched_items(items, lines, boxes):
    """One-to-one geometric assignment, without consulting predicted text."""
    if len(lines) != len(boxes):
        raise ValueError('prediction_geometry_count')
    pairs=[]
    for reference,item in enumerate(items):
        x,y,w,h=item['box']
        if w<=0 or h<=0:raise ValueError('reference_box')
        for prediction,box in enumerate(boxes):
            a,b,c,d=box
            if c<=0 or d<=0:raise ValueError('prediction_box')
            if not (x<=a+c/2<=x+w and y<=b+d/2<=y+h):continue
            intersection=max(0,min(x+w,a+c)-max(x,a))*max(0,min(y+h,b+d)-max(y,b))
            union=w*h+c*d-intersection
            iou=intersection/union
            if iou>=.05:pairs.append((-iou,reference,prediction))
    used_reference=set();used_prediction=set();matches={}
    for _,reference,prediction in sorted(pairs):
        if reference in used_reference or prediction in used_prediction:continue
        matches[reference]=prediction;used_reference.add(reference);used_prediction.add(prediction)
    scored=[]
    for reference,item in enumerate(items):
        prediction=matches.get(reference)
        actual=lines[prediction] if prediction is not None else ''
        difference=('exact' if item['text']==actual else 'missing_detection' if prediction is None
                    else 'case_only' if item['text'].casefold()==actual.casefold()
                    else 'layout_whitespace_only' if ''.join(item['text'].split())==''.join(actual.split())
                    else 'other')
        scored.append({'reference':item['text'],'actual':actual,'kind':item['kind'],
                       'prediction_index':prediction,'missing_detection':prediction is None,
                       'difference_kind':difference,
                       **measure(item['text'],actual)})
    return scored,[i for i in range(len(lines)) if i not in used_prediction]


def score(references, predictions):
    result=[]
    totals={'cases':0,'operation_errors':0,'known_items':0,'exact_items':0,'missing_items':0,
            'char_errors':0,'reference_chars':0,'word_errors':0,'reference_words':0,
            'complete_regions':0,'exact_complete_regions':0,'unmatched_predictions':0}
    for identifier,reference in references['cases'].items():
        prediction=predictions[identifier]
        if prediction['status']!='ok':totals['operation_errors']+=1
        items,unmatched=matched_items(reference['items'],prediction['lines'],prediction['boxes'])
        totals['cases']+=1;totals['known_items']+=len(items)
        totals['exact_items']+=sum(item['exact'] for item in items) if prediction['status']=='ok' else 0
        totals['missing_items']+=sum(item['missing_detection'] for item in items)
        totals['unmatched_predictions']+=len(unmatched)
        for key in ('char_errors','reference_chars','word_errors','reference_words'):
            totals[key]+=sum(item[key] for item in items)
        full=None
        if reference['complete']:
            ordered=sorted(reference['items'],key=lambda item:(item['box'][1],item['box'][0]))
            full=measure('\n'.join(item['text'] for item in ordered),'\n'.join(prediction['lines']))
            totals['complete_regions']+=1
            totals['exact_complete_regions']+=full['exact'] and prediction['status']=='ok'
        result.append({'id':identifier,'items':items,'full_region':full,'unmatched_prediction_indices':unmatched,
                       'reference_complete':reference['complete'],'uncertainty':reference['uncertainty']})
    return {'totals':totals,'cases':result,
            'scope':'known-item edit counts exclude unmatched predictions; complete-region exactness includes every raw line; partial frames never establish full-region accuracy'}


def validate_ids(references):
    if not 0<len(references['cases'])<=32:raise ValueError('case_bound')
    if any(not re.fullmatch(r'[a-zA-Z0-9_-]{1,64}',key) for key in references['cases']):
        raise ValueError('case_id')


def run(folder, config, reference_path, output, strategy='full_frame'):
    import cv2
    from video_ocr_report import Model, local
    folder,config,reference_path,output=map(local,(folder,config,reference_path,output))
    if output.exists():raise ValueError('output_exists')
    references=json.loads(reference_path.read_bytes())
    validate_ids(references)
    reference_hash,config_hash=digest(reference_path),digest(config)
    model=Model(config);predictions={};started=time.monotonic();failure=None
    try:
        for identifier,reference in references['cases'].items():
            if digest(reference_path)!=reference_hash or digest(config)!=config_hash:raise ValueError('frozen_input_changed')
            image=local(folder/identifier/'source.png')
            if digest(image)!=reference['image_sha256']:raise ValueError('image_changed')
            # Match the existing report's BGR -> gray conversion exactly.
            bgr=cv2.imread(str(image),cv2.IMREAD_COLOR)
            if bgr is None:raise ValueError('image_read')
            gray=cv2.cvtColor(bgr,cv2.COLOR_BGR2GRAY)
            baseline=model.recognize(gray)
            if strategy=='full_plus_four_tiles':
                passes=[baseline]
                height,width=gray.shape
                for x1,y1,x2,y2 in tile_regions(width,height):
                    value=model.recognize(gray[y1:y2,x1:x2])
                    value['boxes']=[[x+x1,y+y1,w,h] for x,y,w,h in value['boxes']]
                    value['source_bounds']=[x1,y1,x2,y2];passes.append(value)
                predictions[identifier]=combine_passes(passes)
            else:predictions[identifier]=baseline
            if not model.worker.alive:raise ValueError('model_transport_failed')
    except Exception as error:failure=type(error).__name__
    finally:model.close()
    for identifier in references['cases']:
        predictions.setdefault(identifier,{'status':'unstarted','lines':[],'boxes':[]})
    artifact={'reference_sha256':reference_hash,'config_sha256':config_hash,'predictions':predictions,
              'cleanup_verified':model.worker.cleanup_verified,'final_integrity_verified':model.final_integrity_verified,
              'elapsed_seconds':round(time.monotonic()-started,2),'failure_type':failure,'strategy':strategy,
              'audit_source_sha256':digest(Path(__file__)),
              'scores':score(references,predictions)}
    output.write_text(json.dumps(artifact,ensure_ascii=False,indent=2),encoding='utf-8')
    return artifact['scores']['totals']


def render(folder, reference_path, paths, output):
    folder=local_path(Path(folder));reference=json.loads(local_path(Path(reference_path)).read_bytes())
    output=local_path(Path(output));validate_ids(reference)
    artifacts={Path(path).stem:json.loads(local_path(Path(path)).read_bytes()) for path in paths}
    expected=digest(reference_path)
    if any(artifact['reference_sha256']!=expected for artifact in artifacts.values()):raise ValueError('reference_binding')
    escape=html.escape;sections=[];summary=[]
    for name,artifact in artifacts.items():
        value=artifact['scores']['totals'];summary.append(f'<tr><td>{escape(name)}</td><td>{value["exact_items"]}/{value["known_items"]}</td><td>{value["missing_items"]}</td><td>{value["char_errors"]}/{value["reference_chars"]}</td><td>{value["word_errors"]}/{value["reference_words"]}</td><td>{value["exact_complete_regions"]}/{value["complete_regions"]}</td><td>{value["operation_errors"]}</td></tr>')
    for identifier,case in reference['cases'].items():
        rows=[]
        for number,item in enumerate(case['items']):
            cells=[]
            for artifact in artifacts.values():
                result=next(row for row in artifact['scores']['cases'] if row['id']==identifier)['items'][number]
                diagnostic={'case_only':'Yalnızca büyük/küçük harf farkı','layout_whitespace_only':'Yalnızca boşluk/yerleşim farkı','missing_detection':'Öğe tespit edilmedi','exact':'Birebir aynı','other':'Metin veya noktalama farkı'}.get(result.get('difference_kind'),'')
                cells.append(f'<td><pre>{escape(result["actual"])}</pre><small>Harf farkı: {result["char_errors"]}; kelime farkı: {result["word_errors"]}. {diagnostic}</small></td>')
            rows.append(f'<tr><td><pre>{escape(item["text"])}</pre><small>{escape(item["kind"])}</small></td>{"".join(cells)}</tr>')
        raw=[]
        for name,artifact in artifacts.items():
            prediction=artifact['predictions'][identifier]
            raw.append(f'<h4>{escape(name)} — {escape(prediction["status"])}</h4><pre>{escape(chr(10).join(prediction["lines"]))}</pre>')
        uncertainty='; '.join(case['uncertainty']) or 'Görüntüdeki bütün metinler referansa dahil edildi.'
        header=''.join(f'<th>{escape(name)}</th>' for name in artifacts)
        sections.append(f'<section><h2>{escape(identifier)}</h2><p>Tam bölge referansı: {"var" if case["complete"] else "yok; kısmi"}. {escape(uncertainty)}</p><a href="{identifier}/source.png"><img loading="lazy" src="{identifier}/overview.jpg" width="1280"></a><table><tr><th>Görüntüden elle okunan</th>{header}</tr>{"".join(rows)}</table><details><summary>Tüm ham OCR çıktıları</summary>{"".join(raw)}</details></section>')
    document='''<!doctype html><html lang="tr"><meta charset="utf-8"><title>OCR doğruluk kontrolü</title><style>body{background:#10151d;color:#e8eef8;font:16px system-ui;margin:24px}p{max-width:1100px;line-height:1.6}table{border-collapse:collapse;width:100%}td,th{border:1px solid #63718a;padding:10px;vertical-align:top}pre{white-space:pre-wrap;font:inherit}img{max-width:100%;height:auto}section{margin-top:40px}h1,h2{color:#94c8ff}a{color:#94c8ff}small{color:#b8c6db}</style><h1>OCR doğruluk kontrolü</h1><p>Referanslar görüntüden asistan tarafından elle yazıldı. Kullanıcı onayı veya bağımsız test kümesi yoktur. Bütün görüntü OCR'a verildi; altyazı dışı metinler silinmedi. Belirsiz yazı bulunan karelerde yalnızca kesin okunabilen öğelerin harf/kelime farkları ölçülür; bu değerler tam bölge doğruluğu sayılmaz. Eşleşmeyen ham OCR satırları korunur ve kısmi referansta doğru/yanlış diye varsayılmaz. Tam referanslı karelerde fazladan satırlar da tam eşleşmeyi bozar.</p><table><tr><th>Deneme</th><th>Kesin öğe tam eşleşme</th><th>Tespit edilmeyen öğe</th><th>Harf farkı / referans</th><th>Kelime farkı / referans</th><th>Tam bölge eşleşme</th><th>İşlem hatası</th></tr>'''+''.join(summary)+'</table>'+''.join(sections)+'</html>'
    output.write_text(document,encoding='utf-8')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);commands=parser.add_subparsers(dest='command',required=True)
    run_parser=commands.add_parser('run');run_parser.add_argument('--folder',required=True);run_parser.add_argument('--config',required=True);run_parser.add_argument('--references',required=True);run_parser.add_argument('--output',required=True)
    run_parser.add_argument('--strategy',choices=('full_frame','full_plus_four_tiles'),default='full_frame')
    render_parser=commands.add_parser('render');render_parser.add_argument('--folder',required=True);render_parser.add_argument('--references',required=True);render_parser.add_argument('--predictions',nargs='+',required=True);render_parser.add_argument('--output',required=True)
    args=parser.parse_args()
    if args.command=='run':print(json.dumps(run(args.folder,args.config,args.references,args.output,args.strategy)))
    else:render(args.folder,args.references,args.predictions,args.output)
