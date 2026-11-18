"""Prepare an opt-in local OCR profile; no model load, launch, capture or install."""
import argparse
import copy
import hashlib
import json
from pathlib import Path

from subtitle_quality import bounded_bytes, local_path


BASE_DETECTOR = {'channel_order':'BGR_replicated_integer_gray','limit_type':'max',
                 'limit_side_len':960,'mean':[.5,.5,.5],'std':[.5,.5,.5],
                 'thresh':.3,'box_thresh':.5,'max_candidates':1000,
                 'unclip_ratio':1.6,'use_dilation':True,'score_mode':'fast'}


def derive_profile(config, profile):
    if profile!='sensitive':raise ValueError('unknown_profile')
    if (type(config.get('schema_version')) is not int or config.get('schema_version')!=1
            or config.get('bootstrap')!='tools/ocr_stream_candidate_bootstrap.py'
            or config.get('policy',{}).get('execution_mode')!='bounded_stream_v1'
            or config.get('policy',{}).get('network') is not False
            or config.get('policy',{}).get('cpu_only') is not True
            or config.get('recognizer',{}).get('shape')!=[3,48,320]
            or config.get('detector')!=BASE_DETECTOR):
        raise ValueError('unsupported_baseline')
    result=copy.deepcopy(config)
    result['detector']['thresh']=.2
    return result


def validate_frozen(path):
    # Imports/checks existing source, model and finite host inventories only.
    # The heavy OCR packages are imported inside the child worker, never here.
    from ocr_stream_candidate_backend import verify_config
    return verify_config(path)


def prepare(source, output, profile):
    source,output=local_path(Path(source)),local_path(Path(output))
    if source==output:raise ValueError('cannot_replace_baseline')
    receipt=output.with_name(output.name+'.receipt.local.json')
    if output.exists() or receipt.exists():raise ValueError('output_exists')
    raw=bounded_bytes(source,65536);original_hash=hashlib.sha256(raw).hexdigest()
    verified=validate_frozen(source)
    if hashlib.sha256(bounded_bytes(source,65536)).hexdigest()!=original_hash:
        raise ValueError('baseline_changed')
    candidate=derive_profile(verified,profile)
    encoded=json.dumps(candidate,indent=2).encode('utf-8')
    if len(encoded)>65536:raise ValueError('profile_size_limit')
    output.parent.mkdir(parents=True,exist_ok=True)
    with output.open('xb') as stream:stream.write(encoded)
    # Do not mark a prepared profile valid if current source/model binding fails.
    validate_frozen(output)
    result={'status':'prepared','profile':profile,'baseline_sha256':original_hash,
            'config_sha256':hashlib.sha256(encoded).hexdigest(),
            'changed_parameters':{'detector.thresh':{'from':.3,'to':.2}},
            'live_quality_accepted':False,'runtime_default_changed':False}
    with receipt.open('x',encoding='utf-8') as stream:json.dump(result,stream,indent=2)
    return result


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline',required=True);parser.add_argument('--output',required=True)
    parser.add_argument('--profile',choices=('sensitive',),required=True);args=parser.parse_args()
    try:print(json.dumps(prepare(args.baseline,args.output,args.profile)))
    except Exception as error:
        print(json.dumps({'status':'profile_failed','error_type':type(error).__name__}));raise SystemExit(1)
