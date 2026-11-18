"""Offline user-requested video OCR/report runner. No capture, install or upload.

Runs with the already installed Pillow/OpenCV environment. Model children are
separate pre-resume Jobs. OCR/reference text is private report data, never stdout.
"""
import argparse
import hashlib
import html
import json
import queue
import os
import math
import shutil
from pathlib import Path
import sys
import time

from deepl_persistent import PersistentWorker

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build'


def local(path):
    path = Path(path).resolve()
    if not path.is_relative_to(BUILD.resolve()):
        raise ValueError('report_path_outside_build')
    return path


def digest(path):
    h = hashlib.sha256()
    with Path(path).open('rb') as f:
        for block in iter(lambda: f.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()


class Model:
    def __init__(self, config):
        config = local(config)
        cfg = json.loads(config.read_bytes())
        if cfg['bootstrap'] != 'tools/ocr_report_bootstrap.py' or cfg['policy']['execution_mode'] != 'offline_video_report_v1':
            raise ValueError('wrong_report_configuration')
        self.worker = PersistentWorker([cfg['interpreter_executable'], '-I', '-S', str(ROOT / cfg['bootstrap']),
                                        '--config', str(config), 'worker', '--config', str(config),
                                        '--index', '0', '--deadline', '0', '--serve'],
                                       memory_bytes=512*1024*1024, process_limit=1,
                                       max_request_bytes=9*1024*1024)
        self.count = 0
        try:
            if self.worker._lines.get(timeout=30) != b'READY 1\n':
                raise ValueError('model_not_ready')
        except Exception:
            self.worker.close()
            raise

    def recognize(self, gray):
        height, width = gray.shape
        if not 0 < width <= 3840 or not 0 < height <= 2160:
            raise ValueError('frame_dimensions')
        self.count += 1
        payload = f'{self.count} {width} {height} {width*height}\n'.encode() + gray.tobytes()
        started = time.monotonic()
        # Offline scans can overlap periodic full origin validation and CPU decode.
        # Keep the child's 8-second inference budget; allow its bounded response
        # to arrive without retiring the entire video after scheduler contention.
        response = self.worker.request(payload, timeout=30)
        if response is None:
            return {'status': self.worker.last_status, 'lines': [], 'boxes': [],
                    'elapsed_ms': round((time.monotonic()-started)*1000)}
        data = json.loads(response)
        if data.get('request_id') != self.count or not isinstance(data.get('lines'), list):
            raise ValueError('response_identity')
        if any(not isinstance(t, str) for t in data['lines']):
            raise ValueError('response_text')
        data['elapsed_ms'] = round((time.monotonic()-started)*1000)
        return data

    def close(self):
        import ctypes
        self.final_integrity_verified = False
        try:
            if self.worker.alive:
                self.worker._streams[0].close()
                if self.worker._k.WaitForSingleObject(self.worker._process.hProcess, 5000) == 0:
                    code = ctypes.c_ulong()
                    self.final_integrity_verified = bool(self.worker._k.GetExitCodeProcess(
                        self.worker._process.hProcess, ctypes.byref(code)) and code.value == 0)
        finally:
            self.worker.close()


def run_video(plan_path, index):
    import cv2
    plan_path = local(plan_path)
    plan = json.loads(plan_path.read_bytes())
    item = plan['videos'][index]
    path = local(item['path'])
    if digest(path) != item['sha256']:
        raise ValueError('video_changed')
    folder = local(plan_path.parent / f'video-{index+1}')
    folder.mkdir(exist_ok=True)
    (folder/'frames').mkdir(exist_ok=True)
    (folder/'runner.pid').write_text(str(os.getpid()),encoding='ascii')
    cv2.setNumThreads(2)
    capture = cv2.VideoCapture(str(path), cv2.CAP_FFMPEG, [cv2.CAP_PROP_N_THREADS, plan.get('decoder_threads', 2)])
    if not capture.isOpened():
        raise ValueError('decoder_open_failed')
    fps = capture.get(cv2.CAP_PROP_FPS)
    if not 0 < fps <= 120:
        raise ValueError('video_fps')
    interval = plan['interval_seconds']
    if interval != .25:
        raise ValueError('sampling_not_frozen')
    if digest(plan['model_config']) != plan['model_config_sha256']:
        raise ValueError('model_configuration_changed')
    model = Model(plan['model_config'])
    events = []
    current = None
    frames = samples = errors = 0
    next_time = 0.0
    started = time.monotonic()
    last_progress = started
    samples_path = folder/'samples.local.jsonl'
    prior = []
    if samples_path.exists():
        raw = samples_path.read_bytes()
        valid = []
        for line in raw.splitlines(keepends=True):
            try:
                row = json.loads(line)
            except (ValueError, UnicodeError):
                break
            prior.append(row)
            valid.append(line if line.endswith(b'\n') else line+b'\n')
        backup = folder/f'samples-resume-{len(prior)}.local.jsonl'
        shutil.copy2(samples_path, backup)
        samples_path.write_bytes(b''.join(valid))
        for row in prior:
            key = (row['status'], row['source_text'])
            if current is None or (current['ocr_status'], current['source_text']) != key:
                if current is not None:
                    current['end_seconds'] = row['time_seconds']
                    events.append(current)
                current = {'event_index':len(events), 'start_seconds':row['time_seconds'],
                           'end_seconds':row['time_seconds'], 'first_sample':row['sample_index'],
                           'last_sample':row['sample_index'], 'sample_count':1,
                           'source_text':row['source_text'], 'ocr_status':row['status'],
                           'thumbnail':row['thumbnail'], 'translation_status':'pending' if row['source_text'] else 'not_applicable',
                           'translation_text':''}
            else:
                current['last_sample'] = row['sample_index']
                current['sample_count'] += 1
        samples = len(prior)
        errors = sum(row['status'] != 'ok' for row in prior)
        if prior:
            frames = prior[-1]['frame_index'] + 1
            next_time = (math.floor((frames-1)/fps/interval) + 1)*interval
            if not capture.set(cv2.CAP_PROP_POS_FRAMES, frames):
                raise ValueError('resume_seek_failed')
            (folder/'resume-info.local.json').write_text(json.dumps({'retained_samples':samples,
                'next_frame_index':frames,'new_plan_sha256':digest(plan_path),'decoder_threads':plan.get('decoder_threads',2)}),encoding='utf-8')
    status = 'complete'
    try:
        with samples_path.open('a', encoding='utf-8') as archive:
            while capture.grab():
                timestamp = frames/fps
                frame_index = frames
                frames += 1
                if frames > 150000:
                    raise ValueError('frame_bound')
                if timestamp + 1e-9 < next_time:
                    continue
                ok, image = capture.retrieve()
                if not ok:
                    status = 'decode_error'
                    break
                actual = capture.get(cv2.CAP_PROP_POS_MSEC)/1000
                if actual >= 0 and (actual > 0 or frame_index == 0):
                    timestamp = actual
                while next_time <= frames/fps:
                    next_time += interval
                if samples >= 10000:
                    raise ValueError('sample_bound')
                gray = cv2.cvtColor(image, cv2.COLOR_BGR2GRAY)
                result = model.recognize(gray)
                source = '\n'.join(result['lines'])
                if result['status'] != 'ok':
                    errors += 1
                thumbnail = f'frames/{samples:05d}.jpg'
                height, width = image.shape[:2]
                preview = cv2.resize(image, (480, round(height*480/width)), interpolation=cv2.INTER_AREA)
                if not cv2.imwrite(str(folder/thumbnail), preview, [cv2.IMWRITE_JPEG_QUALITY, 65]):
                    raise ValueError('preview_write')
                record = {'sample_index': samples, 'frame_index': frame_index, 'time_seconds': timestamp,
                          'thumbnail': thumbnail, 'source_text': source, **result}
                archive.write(json.dumps(record,ensure_ascii=False)+'\n')
                archive.flush()
                key = (result['status'], source)
                if current is None or (current['ocr_status'], current['source_text']) != key:
                    if current is not None:
                        current['end_seconds'] = timestamp
                        events.append(current)
                    current = {'event_index': len(events), 'start_seconds': timestamp, 'end_seconds': timestamp,
                               'first_sample': samples, 'last_sample': samples, 'sample_count': 1,
                               'source_text': source, 'ocr_status': result['status'],
                               'thumbnail': thumbnail, 'translation_status': 'pending' if source else 'not_applicable',
                               'translation_text': ''}
                else:
                    current['last_sample'] = samples
                    current['sample_count'] += 1
                samples += 1
                now = time.monotonic()
                if now-last_progress >= 20:
                    progress = {'video_index': index, 'decoded_frames': frames, 'samples': samples,
                                'events': len(events)+(current is not None), 'ocr_errors': errors,
                                'processed_seconds': round(timestamp,2), 'duration_seconds': item['seconds'],
                                'elapsed_seconds': round(now-started,1)}
                    (folder/'progress.local.json').write_text(json.dumps(progress),encoding='utf-8')
                    print(json.dumps(progress),flush=True)
                    last_progress = now
                if not model.worker.alive:
                    status = 'model_transport_failed'
                    break
        end = frames/fps
        if current is not None:
            current['end_seconds'] = end
            events.append(current)
    finally:
        capture.release()
        model.close()
    result = {'video_index':index,'video_name':path.name,'video_sha256':item['sha256'],
              'plan_sha256':digest(plan_path),'status':status,'fps':fps,'decoded_frames':frames,
              'expected_frames':item['frames'],'sample_interval_seconds':interval,'samples':samples,
              'ocr_errors':errors,'resumed_samples':len(prior),'decoder_threads':plan.get('decoder_threads',2),'elapsed_seconds':round(time.monotonic()-started,2),
              'cleanup_verified':model.worker.cleanup_verified,'final_integrity_verified':model.final_integrity_verified,
              'runner_sha256':digest(Path(__file__)), 'parent_request_timeout_seconds':30,'events':events}
    (folder/'events.local.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
    print(json.dumps({k:result[k] for k in ('video_index','status','decoded_frames','samples','ocr_errors','elapsed_seconds','cleanup_verified')}),flush=True)
    return result


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--run', action='store_true', required=True)
    parser.add_argument('--plan', required=True)
    parser.add_argument('--video-index',type=int,required=True)
    args=parser.parse_args()
    try:
        result=run_video(args.plan,args.video_index)
        return 0 if result['status']=='complete' else 1
    except Exception as error:
        print(json.dumps({'status':'report_failed','error_type':type(error).__name__}),flush=True)
        return 1


if __name__=='__main__':
    raise SystemExit(main())
