"""Owned DeepL child for an explicitly user-requested unreviewed video batch.

This protocol does not impersonate per-line UI confirmation. It translates exact
OCR observations independently, without context, repairs, media or raw logging.
"""
import json
from pathlib import Path
import sys
import time
sys.path.insert(0,str(Path(__file__).resolve().parent))
import deepl_translation_worker as api

MAX_BATCH_BODY = 3072


def body(texts, model):
    if (not isinstance(texts,list) or not 1 <= len(texts) <= 10
            or any(not isinstance(t,str) or not t.strip() or '\x00' in t for t in texts)):
        raise ValueError('invalid_argument')
    value={'text':texts,'source_lang':'EN','target_lang':'TR','model_type':model,
           'split_sentences':'nonewlines','show_billed_characters':True}
    if len(api.encode_body(value)) > MAX_BATCH_BODY:
        raise ValueError('input_too_long')
    return value


def output_record(row):
    """Keep provider whitespace verbatim; reject malformed items independently."""
    if not isinstance(row, dict) or row.get('model_type_used') not in api.ACTUAL_MODEL_TYPES:
        return {'status':'invalid_output','text':''}
    text = row.get('text')
    if (not isinstance(text,str) or len(text.encode('utf-8')) > 16384
            or any(ord(ch)<32 and ch not in '\n\r\t' or ord(ch)==127 for ch in text)):
        return {'status':'invalid_output','text':''}
    value = {'status':'ok' if text.strip() else 'empty_output', 'text':text,
             'model_type_used':row['model_type_used']}
    if 'billed_characters' in row:
        count=row['billed_characters']
        if type(count) is not int or count<0:return {'status':'invalid_output','text':''}
        value['billed_characters']=count
    return value


def handle(config, request):
    result={'request_id':request.get('request_id'),'status':'backend_error'}
    try:
        if request.get('authorization_origin') != 'user_requested_unreviewed_video_batch':
            raise ValueError('invalid_argument')
        if request.get('action') == 'usage':
            return {**result,**api.usage(config)}
        request_body=body(request.get('texts'),config['model_type'])
        key=api.read_key(config)
        started=time.monotonic()
        response=api.http_json(request_body,key,config['endpoint'])
        rows=response.get('translations')
        if not isinstance(rows,list) or len(rows)!=len(request['texts']):
            raise ValueError('protocol_error')
        translated=[]
        for row in rows:
            translated.append(output_record(row))
        result.update(status='ok',translations=translated,inference_ms=round((time.monotonic()-started)*1000),context_used=False)
    except ValueError as error:
        result['status']=str(error) if str(error) in api.SAFE_CODES else 'backend_error'
        if isinstance(error,api.DeepLError):result.update(error.metadata)
    except Exception:
        pass
    return result


def main():
    config=api.load_config(str(Path(sys.argv[1]).resolve()))
    for line in sys.stdin.buffer:
        result={'status':'protocol_error'}
        try:
            if len(line)>32768:raise ValueError('request_bound')
            request=json.loads(line)
            result=handle(config,request)
        except Exception:
            pass
        sys.stdout.buffer.write(json.dumps(result,ensure_ascii=False).encode('utf-8')+b'\n')
        sys.stdout.buffer.flush()


if __name__=='__main__':
    raise SystemExit(main())
