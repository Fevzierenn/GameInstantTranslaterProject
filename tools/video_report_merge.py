"""Verify continuous decoded coverage and merge private segment observations."""
import argparse
import hashlib
import json
import math
from pathlib import Path


def events_from_samples(rows, fps, frames):
    events=[];current=None
    for row in rows:
        stamp=row['frame_index']/fps
        key=(row['status'],row['source_text'],row.get('original_status'))
        if current is None or current['_key']!=key:
            if current is not None:current['end_seconds']=stamp;events.append(current)
            current={'event_index':len(events),'start_seconds':stamp,'end_seconds':stamp,
                     'first_sample':row['sample_index'],'last_sample':row['sample_index'],'sample_count':1,
                     'source_text':row['source_text'],'ocr_status':row['status'],'thumbnail':row['thumbnail'],
                     'translation_status':'pending' if row['source_text'] else 'not_applicable',
                     'translation_text':'','original_ocr_status':row.get('original_status'),'_key':key}
        else:current['sample_count']+=1;current['last_sample']=row['sample_index']
    if current is not None:current['end_seconds']=frames/fps;events.append(current)
    for event in events:del event['_key']
    return events


def merge(folder, video_index=None):
    folder=Path(folder).resolve();plan=json.loads((folder/'plan-v3.local.json').read_bytes())
    parts=json.loads((folder/'segment-plan.local.json').read_bytes())
    continuation=folder/'segment-continuations.local.json'
    tasks=list(parts['tasks'])
    if continuation.exists():tasks+=json.loads(continuation.read_bytes())['tasks']
    results=[]
    for index,item in enumerate(plan['videos']):
        if video_index is not None and index!=video_index:continue
        directory=folder/f'video-{index+1}'
        prefix=parts['prefixes'][index]
        source=directory/'samples.local.jsonl'
        if hashlib.sha256(source.read_bytes()).hexdigest()!=prefix['archive_sha256']:raise ValueError('prefix_changed')
        rows=[json.loads(line) for line in source.read_text(encoding='utf-8').splitlines()]
        if len(rows)!=prefix['retained_samples']:raise ValueError('prefix_count')
        ranges=[(0,prefix['end_frame'])];all_final=True;all_cleanup=True;tail_difference=0
        for name in tasks:
            task_path=Path(name);task=json.loads(task_path.read_bytes())
            if task['video_index']!=index:continue
            result=json.loads((task_path.parent/'result.local.json').read_bytes())
            length=task['end_frame']-task['start_frame']
            difference=length-result['decoded_frames']
            # Container frame counts can be rounded. Preserve and expose a small
            # final EOF discrepancy; never accept an interior decoding gap.
            tail_eof=(result['status']=='decode_error' and task['end_frame']==item['frames'] and 0<difference<=2)
            partial=(result['status']=='model_transport_failed' and 0<result['decoded_frames']<length)
            if not tail_eof and not partial and (result['status']!='complete' or difference):raise ValueError('segment_incomplete')
            if tail_eof:tail_difference=difference
            ranges.append((task['start_frame'],task['start_frame']+result['decoded_frames']))
            all_final &= result['final_integrity_verified'];all_cleanup &= result['cleanup_verified']
            for line in (task_path.parent/'samples.local.jsonl').read_text(encoding='utf-8').splitlines():
                row=json.loads(line)
                row['thumbnail']='../'+str((task_path.parent/row['thumbnail']).relative_to(folder)).replace('\\','/')
                rows.append(row)
        extra=directory/'missing-samples.local.jsonl'
        if extra.exists():
            rows.extend(json.loads(line) for line in extra.read_text(encoding='utf-8').splitlines())
        position=0
        for start,end in sorted(ranges):
            if start!=position or end<start:raise ValueError('coverage_gap_or_overlap')
            position=end
        if position!=item['frames']-tail_difference:raise ValueError('coverage_tail_missing')
        rows.sort(key=lambda row:row['frame_index'])
        count=math.ceil(item['frames']/item['fps']/.25-1e-9)
        if len(rows)!=count:raise ValueError('sample_count')
        for number,row in enumerate(rows):
            if row['sample_index']!=number or row['frame_index']!=math.ceil(number*item['fps']*.25-1e-9):raise ValueError('sample_gap_or_overlap')
        (directory/'all-samples.local.jsonl').write_text(''.join(json.dumps(row,ensure_ascii=False)+'\n' for row in rows),encoding='utf-8')
        retries={}
        if (directory/'retries.local.jsonl').exists():
            for line in (directory/'retries.local.jsonl').read_text(encoding='utf-8').splitlines():
                row=json.loads(line)
                if row['status']=='ok':retries[row['frame_index']]=row
        original_errors=sum(row['status']!='ok' for row in rows)
        for row in rows:
            if row['status']!='ok' and row['frame_index'] in retries:
                value=retries[row['frame_index']]
                row.update(original_status=row['status'],status=value['status'],source_text=value['source_text'])
        data={'video_index':index,'video_name':item['path'].split('\\')[-1],
              'status':'complete_with_metadata_eof_difference' if tail_difference else 'complete',
              'decoded_frames':position,'expected_frames':item['frames'],'samples':len(rows),
              'fps':item['fps'],'sample_interval_seconds':.25,'ocr_errors':sum(row['status']!='ok' for row in rows),
              'metadata_eof_frame_difference':tail_difference,
              'original_ocr_errors':original_errors,'successful_retries':sum(row.get('original_status') is not None for row in rows),
              'cleanup_verified':False,'final_integrity_verified':False,
              'segment_cleanup_verified':all_cleanup,'segment_final_integrity_verified':all_final,
              'prefix_integrity_note':'Interrupted prefix jobs preserve raw samples; orderly final origin check unavailable for interrupted sessions.',
              'coverage_ranges':sorted(ranges),'events':events_from_samples(rows,item['fps'],item['frames'])}
        (directory/'events.local.json').write_text(json.dumps(data,ensure_ascii=False,indent=2),encoding='utf-8')
        results.append({k:v for k,v in data.items() if k!='events'})
    coverage_name='coverage.local.json' if video_index is None else f'coverage-video-{video_index+1}.local.json'
    (folder/coverage_name).write_text(json.dumps(results,indent=2),encoding='utf-8')
    return results


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--folder',required=True)
    parser.add_argument('--video-index',type=int,choices=range(3));args=parser.parse_args()
    print(json.dumps(merge(args.folder,args.video_index)))
