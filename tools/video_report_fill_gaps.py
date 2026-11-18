"""Fill missing scheduled OCR observations after decoded segment coverage ends."""
import argparse
import json
import math
from pathlib import Path
from video_ocr_report import Model, digest, local


def fill(folder, video_index):
    import cv2
    folder=local(folder);plan=json.loads((folder/'plan-v3.local.json').read_bytes())
    parts=json.loads((folder/'segment-plan.local.json').read_bytes());item=plan['videos'][video_index]
    directory=folder/f'video-{video_index+1}'
    sources=[directory/'samples.local.jsonl']
    tasks=list(parts['tasks'])
    continuation=folder/'segment-continuations.local.json'
    if continuation.exists():tasks+=json.loads(continuation.read_bytes())['tasks']
    for name in tasks:
        task_path=Path(name);task=json.loads(task_path.read_bytes())
        if task['video_index']!=video_index:continue
        if not (task_path.parent/'result.local.json').exists():raise ValueError('segments_not_finished')
        sources.append(task_path.parent/'samples.local.jsonl')
    extra=directory/'missing-samples.local.jsonl'
    if extra.exists():sources.append(extra)
    present=set()
    for source in sources:
        for line in source.read_text(encoding='utf-8').splitlines():present.add(json.loads(line)['sample_index'])
    count=math.ceil(item['frames']/item['fps']/.25-1e-9)
    missing=sorted(set(range(count))-present)
    if len(missing)>100:raise ValueError('gap_bound')
    if not missing:return []
    if digest(local(item['path']))!=item['sha256']:raise ValueError('video_changed')
    if digest(local(plan['model_config']))!=plan['model_config_sha256']:raise ValueError('model_changed')
    capture=cv2.VideoCapture(item['path'],cv2.CAP_FFMPEG,[cv2.CAP_PROP_N_THREADS,6]);model=None;summary=[]
    if not capture.isOpened():raise ValueError('decoder_open_failed')
    try:
        model=Model(plan['model_config'])
        with extra.open('a',encoding='utf-8') as stream:
            for number in missing:
                frame=math.ceil(number*item['fps']*.25-1e-9)
                if not capture.set(cv2.CAP_PROP_POS_FRAMES,frame):raise ValueError('seek_failed')
                ok,image=capture.read()
                if not ok or round(capture.get(cv2.CAP_PROP_POS_FRAMES))!=frame+1:raise ValueError('frame_identity')
                result=model.recognize(cv2.cvtColor(image,cv2.COLOR_BGR2GRAY))
                thumbnail=f'frames/gap-{number:05d}.jpg';height,width=image.shape[:2]
                if not cv2.imwrite(str(directory/thumbnail),cv2.resize(image,(480,round(height*480/width))),[cv2.IMWRITE_JPEG_QUALITY,65]):raise ValueError('preview_write')
                row={'sample_index':number,'frame_index':frame,'time_seconds':frame/item['fps'],
                     'thumbnail':thumbnail,'source_text':'\n'.join(result['lines']),'sampling_origin':'explicit_gap_fill',**result}
                stream.write(json.dumps(row,ensure_ascii=False)+'\n');stream.flush()
                summary.append({'sample_index':number,'status':result['status']})
    finally:
        capture.release()
        if model:model.close()
    (directory/'gap-summary.local.json').write_text(json.dumps({'filled':summary,'cleanup_verified':model.worker.cleanup_verified,'final_integrity_verified':model.final_integrity_verified}))
    return summary


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--folder',required=True);p.add_argument('--video-index',required=True,type=int,choices=range(3));a=p.parse_args()
    print(json.dumps(fill(a.folder,a.video_index)))
