"""Translate exact unique observations from private reports in bounded batches.

May be re-run to translate newly completed videos; caches exact successes only.
No media upload, automatic paid upgrade, provider fallback or OCR correction.
"""
import argparse
import hashlib
import json
from pathlib import Path
import sys
import time
from deepl_persistent import PersistentWorker
from video_translation_worker import body

ROOT=Path(__file__).resolve().parents[1]


def write_json(path, value):
    temporary=path.with_name(path.name+'.tmp')
    temporary.write_text(json.dumps(value,ensure_ascii=False,indent=2),encoding='utf-8')
    temporary.replace(path)


def translate(folder,config_path):
    folder=Path(folder).resolve()
    if not folder.is_relative_to(ROOT/'build'):raise ValueError('report_folder')
    config_path=Path(config_path).resolve()
    config=json.loads(config_path.read_bytes())
    cache_path=folder/'translation-cache.local.json'
    cache=json.loads(cache_path.read_bytes()) if cache_path.exists() else {}
    source=[];seen=set()
    paths=list(folder.glob('video-*/events.local.json'))
    def add(text):
        if text and text not in seen:
            seen.add(text)
            if not text.strip():
                cache[text]={'status':'not_applicable_whitespace','translation_text':''}
                return
            if text not in cache or cache[text].get('status') not in ('ok','empty_output'):source.append(text)
    for path in paths:
        data=json.loads(path.read_bytes())
        for event in data['events']:add(event['source_text'])
    sample_paths=list(folder.glob('video-*/samples.local.jsonl'))+list(folder.glob('segments/*/samples.local.jsonl'))
    sample_paths+=list(folder.glob('video-*/retries.local.jsonl'))
    sample_paths+=list(folder.glob('video-*/missing-samples.local.jsonl'))
    for path in sample_paths:
        for line in path.read_text(encoding='utf-8').splitlines():
            try:record=json.loads(line)
            except ValueError:continue
            add(record['source_text'])
    child=None;counter=0;stop_reason=None
    def request(texts=None,usage=False):
        nonlocal child,counter
        if child is None or not child.alive:
            if child:child.close()
            child=PersistentWorker([config['python_executable'],'-I',str(ROOT/'tools/video_translation_worker.py'),str(config_path)])
        counter+=1
        payload={'request_id':counter,'authorization_origin':'user_requested_unreviewed_video_batch'}
        if usage:payload['action']='usage'
        else:payload['texts']=texts
        raw=child.request(json.dumps(payload,ensure_ascii=False).encode('utf-8'),timeout=8)
        if raw is None:return {'status':child.last_status}
        data=json.loads(raw)
        if data.get('request_id')!=counter:raise ValueError('translation_identity')
        return data
    try:
        usage=request(usage=True)
        (folder/'deepl-usage-before.local.json').write_text(json.dumps(usage,indent=2),encoding='utf-8')
        if usage.get('status')!='ok':raise ValueError('usage_unavailable')
        if sum(len(t) for t in source)>usage['remaining']:
            raise ValueError('insufficient_free_quota')
        write_json(cache_path,cache)
        while source:
            batch=[]
            while source and len(batch)<10:
                text=source[0]
                try:body(batch+[text],config['model_type'])
                except ValueError as error:
                    if batch:break
                    reason=str(error) if str(error) in ('input_too_long','invalid_argument') else 'invalid_argument'
                    cache[text]={'status':reason,'translation_text':''};source.pop(0);continue
                batch.append(source.pop(0))
            if not batch:continue
            response=request(batch);attempts=1
            if response.get('status') in ('timeout','request_timeout','network_error','rate_limited'):
                time.sleep(2 if response['status']=='rate_limited' else .4)
                response=request(batch);attempts=2
            status=response.get('status','backend_error')
            if status=='ok':
                if len(response['translations'])!=len(batch):raise ValueError('translation_count')
                for text,value in zip(batch,response['translations']):
                    cache[text]={'status':value.get('status','ok'),'translation_text':value['text'],'model_type_used':value.get('model_type_used'),
                                 'billed_characters':value.get('billed_characters'),'attempts':attempts,
                                 'source_sha256':hashlib.sha256(text.encode('utf-8')).hexdigest(),
                                 'context_used':False,'authorization_origin':'user_requested_unreviewed_video_batch'}
            else:
                for text in batch:cache[text]={'status':status,'translation_text':'','attempts':attempts}
                if status in ('quota_exhausted','auth_failed','rate_limited','credential_missing','credential_invalid','endpoint_key_mismatch'):
                    stop_reason=status
            write_json(cache_path,cache)
            print(json.dumps({'translation_batches':counter-1,'unique_successes':sum(v['status']=='ok' for v in cache.values()),'remaining_sources':len(source),'last_status':status}),flush=True)
            if stop_reason:break
        (folder/'deepl-usage-after.local.json').write_text(json.dumps(request(usage=True),indent=2),encoding='utf-8')
    finally:
        if child:child.close()
    for path in paths:
        data=json.loads(path.read_bytes())
        for event in data['events']:
            text=event['source_text']
            if text:
                value=cache.get(text,{'status':stop_reason or 'unstarted','translation_text':''})
                event['translation_status']=value['status'];event['translation_text']=value['translation_text']
                event['translation_method']='DeepL quality_optimized requested, context-free exact OCR batch'
        write_json(path,data)
    return {'unique_successes':sum(v['status']=='ok' for v in cache.values()),
            'unique_whitespace':sum(v['status']=='not_applicable_whitespace' for v in cache.values()),
            'unique_errors':sum(v['status'] not in ('ok','not_applicable_whitespace') for v in cache.values()),'stop_reason':stop_reason}


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--folder',required=True);p.add_argument('--config',required=True);a=p.parse_args()
    try:print(json.dumps(translate(a.folder,a.config)));return 0
    except Exception as error:print(json.dumps({'status':'translation_failed','error_type':type(error).__name__}));return 1


if __name__=='__main__':raise SystemExit(main())
