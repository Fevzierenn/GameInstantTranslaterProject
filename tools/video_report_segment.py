"""Bounded offline segment OCR using the frozen report model, never live capture."""
import argparse
import json
import math
from pathlib import Path
import time
from video_ocr_report import Model, digest, local


def first_sample_quarter(start_frame, fps):
    quarter=max(0,math.floor(start_frame/fps/.25))
    while math.ceil(quarter*fps*.25-1e-9)<start_frame:
        quarter+=1
    return quarter


def run(plan_path, task_path):
    import cv2
    plan_path,task_path=local(plan_path),local(task_path)
    plan=json.loads(plan_path.read_bytes()); task=json.loads(task_path.read_bytes())
    item=plan['videos'][task['video_index']]
    start,end=task['start_frame'],task['end_frame']
    if not (type(start) is int and type(end) is int and 0<=start<end<=item['frames']<=150000):raise ValueError('segment_range')
    if digest(local(item['path']))!=item['sha256']:raise ValueError('video_changed')
    if digest(local(plan['model_config']))!=plan['model_config_sha256']:raise ValueError('model_changed')
    folder=task_path.parent; (folder/'frames').mkdir(exist_ok=True)
    if (folder/'samples.local.jsonl').exists():raise ValueError('segment_already_started')
    cv2.setNumThreads(2)
    capture=cv2.VideoCapture(item['path'],cv2.CAP_FFMPEG,[cv2.CAP_PROP_N_THREADS,6])
    if not capture.isOpened():raise ValueError('decoder_open_failed')
    fps=capture.get(cv2.CAP_PROP_FPS)
    if abs(fps-item['fps'])>1e-6:raise ValueError('video_fps_changed')
    if start and not capture.set(cv2.CAP_PROP_POS_FRAMES,start):raise ValueError('seek_failed')
    if round(capture.get(cv2.CAP_PROP_POS_FRAMES))!=start:raise ValueError('seek_identity')
    model=Model(plan['model_config']); frame=start; samples=0; errors=0; started=time.monotonic(); last=started
    quarter=first_sample_quarter(start,fps)
    target=math.ceil(quarter*fps*.25-1e-9)
    status='complete'
    try:
        with (folder/'samples.local.jsonl').open('x',encoding='utf-8') as stream:
            while frame<end:
                if not capture.grab():status='decode_error';break
                index=frame;frame+=1
                if index<target:continue
                if index!=target:raise ValueError('sample_schedule')
                ok,image=capture.retrieve()
                if not ok:status='decode_error';break
                if round(capture.get(cv2.CAP_PROP_POS_FRAMES))!=frame:raise ValueError('frame_identity')
                result=model.recognize(cv2.cvtColor(image,cv2.COLOR_BGR2GRAY))
                errors+=result['status']!='ok'
                thumbnail=f'frames/{quarter:05d}.jpg'
                height,width=image.shape[:2]
                if not cv2.imwrite(str(folder/thumbnail),cv2.resize(image,(480,round(height*480/width))),[cv2.IMWRITE_JPEG_QUALITY,65]):raise ValueError('preview_write')
                record={'sample_index':quarter,'frame_index':index,'time_seconds':index/fps,
                        'thumbnail':thumbnail,'source_text':'\n'.join(result['lines']),**result}
                stream.write(json.dumps(record,ensure_ascii=False)+'\n');stream.flush()
                samples+=1;quarter+=1;target=math.ceil(quarter*fps*.25-1e-9)
                if time.monotonic()-last>=20:
                    (folder/'progress.local.json').write_text(json.dumps({'decoded_frames':frame-start,'segment_frames':end-start,'samples':samples,'ocr_errors':errors,'elapsed_seconds':round(time.monotonic()-started,1)}))
                    last=time.monotonic()
                if not model.worker.alive:status='model_transport_failed';break
    finally:
        capture.release();model.close()
    summary={'status':status,'video_index':task['video_index'],'start_frame':start,'end_frame':end,
             'decoded_frames':frame-start,'samples':samples,'ocr_errors':errors,
             'cleanup_verified':model.worker.cleanup_verified,'final_integrity_verified':model.final_integrity_verified,
             'runner_sha256':digest(Path(__file__)),'parent_request_timeout_seconds':30,
             'model_config_sha256':plan['model_config_sha256'],'elapsed_seconds':round(time.monotonic()-started,2)}
    (folder/'result.local.json').write_text(json.dumps(summary,indent=2))
    return summary


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--plan',required=True);p.add_argument('--task',required=True);a=p.parse_args()
    try:
        result=run(a.plan,a.task);print(json.dumps(result));raise SystemExit(0 if result['status']=='complete' else 1)
    except Exception as error:
        print(json.dumps({'status':'segment_failed','error_type':type(error).__name__}));raise SystemExit(1)
