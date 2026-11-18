"""Retry only failed private OCR samples; preserve the original archive verbatim."""
import argparse
import json
from pathlib import Path
import sys
import time
from video_ocr_report import Model, digest, local


def retry(plan_path, video_index=None):
    import cv2
    plan_path=local(plan_path)
    plan=json.loads(plan_path.read_bytes())
    if digest(plan['model_config'])!=plan['model_config_sha256']:raise ValueError('configuration_changed')
    results=[]
    for index,item in enumerate(plan['videos']):
        if video_index is not None and index!=video_index:continue
        folder=plan_path.parent/f'video-{index+1}'
        samples_path=folder/'all-samples.local.jsonl'
        paths=[samples_path] if samples_path.exists() else [folder/'samples.local.jsonl',
              *sorted(plan_path.parent.glob(f'segments/v{index+1}-*/samples.local.jsonl'))]
        by_frame={}
        for path in paths:
            # Active producers may have an incomplete final write. Only complete
            # flushed lines are eligible; finalization rechecks the full archive.
            raw=path.read_text(encoding='utf-8')
            for line in raw.splitlines(keepends=True):
                if not line.endswith('\n'):continue
                row=json.loads(line);frame=row['frame_index']
                if frame in by_frame:raise ValueError('duplicate_retry_frame')
                by_frame[frame]=row
        rows=[by_frame[key] for key in sorted(by_frame)]
        succeeded=set()
        prior=folder/'retries.local.jsonl'
        if prior.exists():
            for line in prior.read_text(encoding='utf-8').splitlines():
                value=json.loads(line)
                if value['status']=='ok':succeeded.add(value['frame_index'])
        failed=[row for row in rows if row['status']!='ok' and row['frame_index'] not in succeeded]
        if not failed:continue
        if len(failed)>100:raise ValueError('retry_bound')
        if digest(local(item['path']))!=item['sha256']:raise ValueError('video_changed')
        capture=cv2.VideoCapture(item['path'],cv2.CAP_FFMPEG,[cv2.CAP_PROP_N_THREADS,6])
        if not capture.isOpened():raise ValueError('decoder_open_failed')
        model=None
        try:
            with (folder/'retries.local.jsonl').open('a',encoding='utf-8') as archive:
                for row in failed:
                    if model is None or not model.worker.alive:
                        if model:model.close()
                        model=Model(plan['model_config'])
                    frame=row['frame_index']
                    if not capture.set(cv2.CAP_PROP_POS_FRAMES,frame):raise ValueError('seek_failed')
                    ok,image=capture.read()
                    position=round(capture.get(cv2.CAP_PROP_POS_FRAMES))
                    if not ok or position!=frame+1:raise ValueError('retry_frame_identity')
                    value=model.recognize(cv2.cvtColor(image,cv2.COLOR_BGR2GRAY))
                    result={'sample_index':row['sample_index'],'frame_index':frame,'time_seconds':row['time_seconds'],
                            'original_status':row['status'],'source_text':'\n'.join(value['lines']),**value}
                    archive.write(json.dumps(result,ensure_ascii=False)+'\n');archive.flush()
                    results.append({'video_index':index,'sample_index':row['sample_index'],'status':value['status']})
        finally:
            capture.release()
            if model:model.close()
    (plan_path.parent/'retry-summary.local.json').write_text(json.dumps(results,indent=2),encoding='utf-8')
    return results


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--plan',required=True)
    parser.add_argument('--video-index',type=int,choices=range(3));args=parser.parse_args()
    try:print(json.dumps(retry(args.plan,args.video_index)))
    except Exception as error:
        print(json.dumps({'status':'retry_failed','error_type':type(error).__name__}));sys.exit(1)
