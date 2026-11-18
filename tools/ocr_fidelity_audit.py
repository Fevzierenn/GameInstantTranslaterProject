"""Private selected-region OCR audit; unjudged areas never become hits or misses."""
import argparse
import hashlib
import html
import json
from pathlib import Path
import re
import time

from subtitle_quality import measure, local_path

# Frozen selected-region review rules. A prediction over an incompletely
# annotated area is unjudged, never a hit or a miss; clipped text is never
# completed from game knowledge.
RULES_VERSION='region_reference_rules_v1'
CASE_CATEGORIES=('subtitle_strip','verified_blank','clipped_boundary','selected_region')
ITEM_KINDS=('subtitle','tattoo','clothing','watermark','HUD_number','bottle_label','world_label','name')


def duration_summary(samples):
    """Offline per-request wall times in ms; no live capture or display claim."""
    values=sorted(int(value) for value in samples if type(value) in (int,float) and value>=0)
    if not values:return {'count':0}
    middle=len(values)//2
    p50=values[middle] if len(values)%2 else round((values[middle-1]+values[middle])/2)
    return {'count':len(values),'min':values[0],'p50':p50,'max':values[-1]}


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
            # Strip references without line geometry freeze center_inside matching;
            # precise text boxes keep the IoU floor from the full-frame audit.
            if iou>=.05 or item.get('match_rule')=='center_inside':
                pairs.append((-iou,reference,prediction))
    used_reference=set();used_prediction=set();matches={}
    for _,reference,prediction in sorted(pairs):
        if reference in used_reference or prediction in used_prediction:continue
        matches[reference]=prediction;used_reference.add(reference);used_prediction.add(prediction)
    scored=[]
    for reference,item in enumerate(items):
        prediction=matches.get(reference)
        actual=lines[prediction] if prediction is not None else ''
        judged=item.get('judged',True)
        if not judged:difference='unjudged'
        elif item['text']==actual:difference='exact'
        elif prediction is None:difference='missing_detection'
        elif item['text'].casefold()==actual.casefold():difference='case_only'
        elif ''.join(item['text'].split())==''.join(actual.split()):difference='layout_whitespace_only'
        else:difference='other'
        scored_entry={'reference':item['text'],'actual':actual,'kind':item['kind'],'judged':judged,
                      'unjudged_reason':item.get('unjudged_reason'),
                      'prediction_index':prediction,'missing_detection':prediction is None and judged,
                      'difference_kind':difference}
        measured=measure(item['text'],actual)
        if not judged:measured['exact']=False
        scored.append({**scored_entry,**measured})
    return scored,[i for i in range(len(lines)) if i not in used_prediction]


def category_totals(items):
    """Explicit per-kind denominators; unjudged items never enter edit counts."""
    result={}
    for item in items:
        slot=result.setdefault(item['kind'],{'judged_items':0,'exact_items':0,'missing_items':0,
                                              'char_errors':0,'reference_chars':0,
                                              'word_errors':0,'reference_words':0,'unjudged_items':0})
        if item['judged']:
            slot['judged_items']+=1
            slot['exact_items']+=item['exact'];slot['missing_items']+=item['missing_detection']
            for key in ('char_errors','reference_chars','word_errors','reference_words'):slot[key]+=item[key]
        else:slot['unjudged_items']+=1
    return result


def score(references, predictions):
    result=[]
    totals={'cases':0,'operation_errors':0,'known_items':0,'judged_items':0,'unjudged_items':0,
            'unjudged_cases':0,'exact_items':0,'missing_items':0,
            'char_errors':0,'reference_chars':0,'word_errors':0,'reference_words':0,
            'complete_regions':0,'exact_complete_regions':0,'unmatched_predictions':0,
            'blank_regions':0,'blank_false_positive_lines':0,'categories':{}}
    for identifier,reference in references['cases'].items():
        prediction=predictions[identifier]
        if prediction['status']!='ok':totals['operation_errors']+=1
        items,unmatched=matched_items(reference['items'],prediction['lines'],prediction['boxes'])
        judged=[item for item in items if item['judged']]
        totals['cases']+=1;totals['known_items']+=len(judged);totals['judged_items']+=len(judged)
        totals['unjudged_items']+=len(items)-len(judged)
        totals['exact_items']+=sum(item['exact'] for item in judged) if prediction['status']=='ok' else 0
        totals['missing_items']+=sum(item['missing_detection'] for item in judged)
        totals['unmatched_predictions']+=len(unmatched)
        if reference.get('category')=='verified_blank':
            totals['blank_regions']+=1;totals['blank_false_positive_lines']+=len(unmatched)
        if reference.get('category')=='clipped_boundary':totals['unjudged_cases']+=1
        for kind,slot in category_totals(items).items():
            merged=totals['categories'].setdefault(kind,{k:0 for k in slot})
            for key,value in slot.items():merged[key]+=value
        for key in ('char_errors','reference_chars','word_errors','reference_words'):
            totals[key]+=sum(item[key] for item in judged)
        full=None
        if reference['complete'] and len(judged)==len(items):
            # Whole-region exactness needs every visible item judged; a clipped
            # item inside a fully annotated region downgrades it to unscored.
            ordered=sorted(reference['items'],key=lambda item:(item['box'][1],item['box'][0]))
            full=measure('\n'.join(item['text'] for item in ordered),'\n'.join(prediction['lines']))
            totals['complete_regions']+=1
            totals['exact_complete_regions']+=full['exact'] and prediction['status']=='ok'
        result.append({'id':identifier,'category':reference.get('category'),'split':reference.get('split'),
                       'items':items,'full_region':full,'unmatched_prediction_indices':unmatched,
                       'reference_complete':reference['complete'],'uncertainty':reference['uncertainty'],
                       'duration_ms':prediction.get('elapsed_ms')})
    totals['request_duration_ms']=duration_summary(
        [case['duration_ms'] for case in result if case['duration_ms'] is not None])
    return {'totals':totals,'cases':result,
            'scope':'judged items only enter hit/miss and edit denominators; unjudged (clipped or '
                    'unannotated-area) predictions stay visible without being hits, misses or false '
                    'positives; known-item scores never imply full-region recall; complete-region '
                    'exactness includes every raw line; durations are offline request wall times, '
                    'not PS5-to-display latency'}


def validate_ids(references):
    if not 0<len(references['cases'])<=32:raise ValueError('case_bound')
    if any(not re.fullmatch(r'[a-zA-Z0-9_-]{1,64}',key) for key in references['cases']):
        raise ValueError('case_id')


def validate_reference_set(references):
    """Frozen selected-region review rules; predictions are never consulted."""
    if references.get('rules_version')!=RULES_VERSION:raise ValueError('rules_version')
    if not isinstance(references.get('frozen_at'),str) or not references['frozen_at']:
        raise ValueError('freeze_time')
    validate_ids(references)
    for case in references['cases'].values():
        if case.get('split') not in ('development','reserved'):raise ValueError('case_split')
        if case.get('category') not in CASE_CATEGORIES:raise ValueError('case_category')
        if not re.fullmatch(r'[0-9a-f]{64}',str(case.get('image_sha256',''))):raise ValueError('case_image_hash')
        complete=case.get('complete');uncertainty=case.get('uncertainty')
        if type(complete) is not bool or not isinstance(uncertainty,list):raise ValueError('case_completeness')
        if any(not isinstance(note,str) or not note for note in uncertainty):raise ValueError('uncertainty_note')
        if complete and uncertainty:raise ValueError('complete_case_uncertainty')
        if not complete and not uncertainty:raise ValueError('partial_case_without_uncertainty')
        items=case.get('items')
        if not isinstance(items,list):raise ValueError('case_items')
        if case['category']=='verified_blank' and not (complete and not items):raise ValueError('blank_case_shape')
        if case['category']=='clipped_boundary' and complete:raise ValueError('clipped_case_complete')
        if case['category']=='clipped_boundary' and any(item.get('judged',True) for item in items):
            raise ValueError('clipped_case_judged_item')
        for item in items:
            if not isinstance(item,dict):raise ValueError('item')
            if not isinstance(item.get('text'),str) or not item['text']:raise ValueError('item_text')
            box=item.get('box')
            if not (isinstance(box,list) and len(box)==4 and all(type(v) is int and v>=0 for v in box)
                    and box[2]>0 and box[3]>0):raise ValueError('item_box')
            if item.get('kind') not in ITEM_KINDS:raise ValueError('item_kind')
            if item.get('match_rule','geometric_iou') not in ('geometric_iou','center_inside'):
                raise ValueError('item_match_rule')
            if item.get('judged',True) is not True and not item.get('unjudged_reason'):
                raise ValueError('unjudged_reason')


def run(folder, config, reference_path, output, strategy='full_frame'):
    import cv2
    from video_ocr_report import Model, local
    folder,config,reference_path,output=map(local,(folder,config,reference_path,output))
    if output.exists():raise ValueError('output_exists')
    references=json.loads(reference_path.read_bytes())
    validate_ids(references)
    if references.get('rules_version'):validate_reference_set(references)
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
        value=artifact['scores']['totals'];durations=value.get('request_duration_ms',{})
        summary.append(f'<tr><td>{escape(name)}</td><td>{value["exact_items"]}/{value["known_items"]}</td><td>{value["missing_items"]}</td><td>{value.get("unjudged_items",0)}</td><td>{value["char_errors"]}/{value["reference_chars"]}</td><td>{value["word_errors"]}/{value["reference_words"]}</td><td>{value["exact_complete_regions"]}/{value["complete_regions"]}</td><td>{value.get("blank_false_positive_lines",0)}</td><td>{value["operation_errors"]}</td><td>{durations.get("p50","-")}</td></tr>')
    for identifier,case in reference['cases'].items():
        rows=[]
        for number,item in enumerate(case['items']):
            cells=[]
            for artifact in artifacts.values():
                result=next(row for row in artifact['scores']['cases'] if row['id']==identifier)['items'][number]
                diagnostic={'case_only':'Yalnızca büyük/küçük harf farkı','layout_whitespace_only':'Yalnızca boşluk/yerleşim farkı','missing_detection':'Öğe tespit edilmedi','exact':'Birebir aynı','other':'Metin veya noktalama farkı','unjudged':'Değerlendirilmedi (kırpık veya eksik referans alanı)'}.get(result.get('difference_kind'),'')
                cells.append(f'<td><pre>{escape(result["actual"])}</pre><small>Harf farkı: {result["char_errors"]}; kelime farkı: {result["word_errors"]}. {diagnostic}</small></td>')
            rows.append(f'<tr><td><pre>{escape(item["text"])}</pre><small>{escape(item["kind"])}</small></td>{"".join(cells)}</tr>')
        raw=[]
        for name,artifact in artifacts.items():
            prediction=artifact['predictions'][identifier]
            raw.append(f'<h4>{escape(name)} — {escape(prediction["status"])}</h4><pre>{escape(chr(10).join(prediction["lines"]))}</pre>')
        uncertainty='; '.join(case['uncertainty']) or 'Görüntüdeki bütün metinler referansa dahil edildi.'
        header=''.join(f'<th>{escape(name)}</th>' for name in artifacts)
        sections.append(f'<section><h2>{escape(identifier)}</h2><p>Tam bölge referansı: {"var" if case["complete"] else "yok; kısmi"}. {escape(uncertainty)}</p><a href="{identifier}/source.png"><img loading="lazy" src="{identifier}/overview.jpg" width="1280"></a><table><tr><th>Görüntüden elle okunan</th>{header}</tr>{"".join(rows)}</table><details><summary>Tüm ham OCR çıktıları</summary>{"".join(raw)}</details></section>')
    document='''<!doctype html><html lang="tr"><meta charset="utf-8"><title>OCR doğruluk kontrolü</title><style>body{background:#10151d;color:#e8eef8;font:16px system-ui;margin:24px}p{max-width:1100px;line-height:1.6}table{border-collapse:collapse;width:100%}td,th{border:1px solid #63718a;padding:10px;vertical-align:top}pre{white-space:pre-wrap;font:inherit}img{max-width:100%;height:auto}section{margin-top:40px}h1,h2{color:#94c8ff}a{color:#94c8ff}small{color:#b8c6db}</style><h1>OCR doğruluk kontrolü</h1><p>Referanslar görüntüden asistan tarafından elle yazıldı. Kullanıcı onayı veya bağımsız test kümesi yoktur. Bütün seçili bölge OCR'a verildi; altyazı dışı metinler silinmedi. Yalnızca tam referanslı ve kırpılmamış öğeler eşleşme/pay denkleminde sayılır; kırpık veya eksik referanslı alanlardaki tahminler değerlendirilmez (isabet ya da ıska sayılmaz) ve ham çıktıda görünür kalır. Eşleşmeyen ham OCR satırları korunur; tam referanslı karelerde fazladan satırlar tam eşleşmeyi bozar, doğrulanmış boş bölgelerde fazladan satır yanlış kabul edilir. Süreler yalnızca çevrimdışı istek ölçümüdür; canlı gecikme değildir.</p><table><tr><th>Deneme</th><th>Kesin öğe tam eşleşme</th><th>Tespit edilmeyen öğe</th><th>Değerlendirilmeyen öğe</th><th>Harf farkı / referans</th><th>Kelime farkı / referans</th><th>Tam bölge eşleşme</th><th>Boş bölge yanlış satırı</th><th>İşlem hatası</th><th>p50 süre (ms)</th></tr>'''+''.join(summary)+'</table>'+''.join(sections)+'</html>'
    output.write_text(document,encoding='utf-8')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);commands=parser.add_subparsers(dest='command',required=True)
    run_parser=commands.add_parser('run');run_parser.add_argument('--folder',required=True);run_parser.add_argument('--config',required=True);run_parser.add_argument('--references',required=True);run_parser.add_argument('--output',required=True)
    run_parser.add_argument('--strategy',choices=('full_frame','full_plus_four_tiles'),default='full_frame')
    render_parser=commands.add_parser('render');render_parser.add_argument('--folder',required=True);render_parser.add_argument('--references',required=True);render_parser.add_argument('--predictions',nargs='+',required=True);render_parser.add_argument('--output',required=True)
    args=parser.parse_args()
    if args.command=='run':print(json.dumps(run(args.folder,args.config,args.references,args.output,args.strategy)))
    else:render(args.folder,args.references,args.predictions,args.output)
