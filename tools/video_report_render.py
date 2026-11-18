"""Render private, exact OCR observations and translations without correcting text."""
import argparse
import html
import json
from pathlib import Path
from urllib.parse import quote


def timestamp(seconds):
    milliseconds = round(seconds * 1000)
    return f'{milliseconds//60000:02d}:{milliseconds//1000%60:02d}.{milliseconds%1000:03d}'


def status_label(status, translation=False):
    labels={'ok':'Çevrildi' if translation else 'Sonuç alındı',
            'timeout':'Süre doldu','request_timeout':'Süre doldu','pending':'Bekliyor',
            'unstarted':'Başlatılmadı','not_applicable':'Uygulanmaz',
            'not_applicable_whitespace':'Yalnızca boşluk; uygulanmaz',
            'empty_output':'Sağlayıcı boş çeviri döndürdü','invalid_output':'Geçersiz yanıt',
            'backend_error':'İşlem hatası','resource_limit':'Kaynak sınırı',
            'input_too_long':'İstek boyut sınırı','network_error':'Bağlantı hatası'}
    return labels.get(status,status)


def render(folder):
    folder = Path(folder).resolve()
    cache = json.loads((folder/'translation-cache.local.json').read_bytes()) if (folder/'translation-cache.local.json').exists() else {}
    escape = html.escape
    sections = []
    plain = ['VIDEO OCR VE TÜRKÇE ÇEVİRİ RAPORU',
             'Her 250 ms için tam görüntü OCR taraması. OCR çıktıları düzeltilmeden korunmuştur.',
             'Boş okuma, ekranda yazı bulunmadığını kanıtlamaz. Bağımsız doğruluk ölçümü yapılmadı.']
    summaries = []
    for path in sorted(folder.glob('video-*/events.local.json')):
        data = json.loads(path.read_bytes())
        rows = []
        lines = [data['video_name']]
        errors = translated = nonempty = 0
        for event in data['events']:
            source = event['source_text']
            value = cache.get(source, {})
            translation = value.get('translation_text', event.get('translation_text', ''))
            state = value.get('status', event.get('translation_status', 'pending')) if source else 'not_applicable'
            nonempty += bool(source.strip())
            translated += bool(source.strip()) and state == 'ok'
            errors += event['ocr_status'] != 'ok'
            kind = 'error' if event['ocr_status'] != 'ok' else ('text' if source.strip() else 'blank')
            source_display = source or ('OCR boş döndü — ekranda yazı yok anlamına gelmez.' if kind == 'blank' else 'OCR okunamadı.')
            if source and not source.strip():source_display='OCR yalnızca boşluk üretti. Ham çıktı:\n'+source
            tr_display = translation or ('Uygulanmaz' if not source.strip() else f'Çeviri alınamadı: {state}')
            start, end = timestamp(event['start_seconds']), timestamp(event['end_seconds'])
            status = f"OCR: {status_label(event['ocr_status'])} / Çeviri: {status_label(state,True)} / {event['sample_count']} örnek"
            if event.get('original_ocr_status'):
                status += f" / Yeniden okundu; ilk sonuç: {event['original_ocr_status']}"
            thumbnail = quote(f"{path.parent.name}/{event['thumbnail']}", safe='/')
            rows.append(f'<tr data-kind="{kind}"><td><button onclick="seekVideo(\'{path.parent.name}\',{event["start_seconds"]})">{start}</button>–{end}<details><summary>Kare</summary><img loading="lazy" width="480" src="{thumbnail}" alt="İlk örneğin görüntüsü"></details></td><td><pre>{escape(source_display)}</pre></td><td><pre>{escape(tr_display)}</pre></td><td>{escape(status)}</td></tr>')
            lines.extend([f'[{start} – {end}] {status}', 'OCR: '+source_display, 'TR: '+tr_display, ''])
        summary = {key:data[key] for key in ('video_name','status','decoded_frames','expected_frames','samples','ocr_errors','cleanup_verified','final_integrity_verified')}
        summary.update(events=len(data['events']), nonempty_events=nonempty, translated_events=translated, ocr_error_events=errors)
        summaries.append(summary)
        (path.parent/'ocr-turkce.txt').write_text('\n'.join(lines), encoding='utf-8')
        plain.extend(['', *lines])
        media = '../test-media/'+quote(data['video_name'])
        processing='Tarama tamamlandı' if data['status']=='complete' else ('Tarama bitti; dosyanın kare sayısında fark var' if data['status']=='complete_with_metadata_eof_difference' else 'Tarama eksik')
        caption = f"{processing}. {data['decoded_frames']}/{data['expected_frames']} kare çözümlendi; {data['samples']} OCR örneği; {len(data['events'])} ardışık sonuç; {errors} OCR hata aralığı; {translated}/{nonempty} metin aralığı çevrildi."
        sections.append(f'<section><h2>{escape(data["video_name"])}</h2><p>{caption}</p><video id="{path.parent.name}" controls preload="none" src="{media}"></video><table><thead><tr><th>Zaman / kare</th><th>OCR aynen</th><th>Türkçe çeviri</th><th>Durum</th></tr></thead><tbody>{"".join(rows)}</tbody></table></section>')
    document = '''<!doctype html><html lang="tr"><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>Video OCR ve çeviri raporu</title>
<style>body{font:16px system-ui;margin:24px;background:#10151d;color:#e6edf5}h1,h2{color:#95c9ff}p{max-width:1000px;line-height:1.6}table{width:100%;border-collapse:collapse;table-layout:fixed}th,td{border:1px solid #354154;padding:10px;vertical-align:top}th:first-child{width:23%}th:last-child{width:15%}pre{white-space:pre-wrap;overflow-wrap:anywhere;font:inherit;margin:0}video{width:min(100%,800px);max-height:450px}button,select,input{font:inherit;padding:7px;background:#25364c;color:white;border:1px solid #7590af}img{max-width:100%;height:auto}section{margin-top:48px}tr[data-kind=error]{background:#522c31}nav{position:sticky;top:0;background:#10151d;padding:10px;z-index:1}a{color:#95c9ff}</style>
<h1>Video OCR ve Türkçe çeviri raporu</h1>
<p>Üç videonun tamamı boyunca her 250 ms'de bir, tam görüntü üzerinde OCR uygulanır. Birbirini izleyen tamamen aynı sonuçlar tek zaman aralığında birleştirilir. Her video klasöründeki all-samples.local.jsonl tüm ham örnekleri, retries.local.jsonl yeniden okuma denemelerini içerir. Zaman aralığının sonu sonraki örneğe kadar olan gösterim sınırıdır, yazının gerçek kaybolma zamanı değildir. 250 ms'den kısa yazılar kaçabilir. Önizleme kareleri küçültülmüştür; OCR kaynağı orijinal çözünürlükte gri görüntüdür, tespit modeli kendi ölçeklemesini uygular. OCR çıktıları aynen korunur; yanlış karakter, eksik kelime ve boş sonuçlar düzeltilmez. Boş sonuç ekranda yazı olmadığı anlamına gelmez. Tüm videolara ait bağımsız, elle doğrulanmış referans bulunmadığından doğruluk yüzdesi verilmez.</p>
<p>Türkçe metinler, OCR'ın aynen ürettiği İngilizce girdinin DeepL çevirisidir; hatalı OCR girdisi hatalı çeviriye yol açabilir. quality_optimized talep edilir, önceki sahne bağlamı gönderilmez. Model ve işlem durumları özel çeviri önbelleğinde saklanır. Yalnızca metin çevrilir, video yüklenmez. <a href="https://developers.deepl.com/api-reference/translate/request-translation">DeepL metin çeviri sözleşmesi</a>. Zaman düğmeleri yerel orijinal videoya gider; video dosyaları aynı proje içinde kalmalıdır.</p>
<nav><label>Göster <select id="kind" onchange="filterRows()"><option value="all">Tüm sonuçlar</option><option value="text">Metin okunanlar</option><option value="blank">Boş okumalar</option><option value="error">OCR hataları</option></select></label> <input id="query" placeholder="OCR veya çeviride ara" oninput="filterRows()"></nav>
'''+''.join(sections)+'''<script>function seekVideo(id,t){const v=document.getElementById(id);if(v.readyState>=1){v.currentTime=t;}else{v.addEventListener('loadedmetadata',()=>{v.currentTime=t;},{once:true});v.load();}v.scrollIntoView({block:'center'});}function filterRows(){const k=document.getElementById('kind').value,q=document.getElementById('query').value.toLocaleLowerCase('tr');document.querySelectorAll('tr[data-kind]').forEach(r=>r.hidden=!((k==='all'||r.dataset.kind===k)&&r.textContent.toLocaleLowerCase('tr').includes(q)));}</script></html>'''
    if len(summaries)!=3 or any(not row['status'].startswith('complete') for row in summaries):
        document=document.replace('<h1>Video OCR ve Türkçe çeviri raporu</h1>', '<h1>DEVAM EDİYOR — Geçici OCR raporu</h1><p>Bu dosya henüz tüm videoları kapsamıyor. Tamamlanmış aralıklar ve işlem durumları aşağıda gösterilir.</p>')
        plain.insert(0,'DEVAM EDİYOR — tüm videolar henüz tamamlanmadı.')
    (folder/'rapor.html').write_text(document, encoding='utf-8')
    (folder/'rapor.txt').write_text('\n'.join(plain), encoding='utf-8')
    (folder/'summary.local.json').write_text(json.dumps(summaries, indent=2), encoding='utf-8')
    return summaries


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--folder', required=True)
    args = parser.parse_args()
    print(json.dumps(render(args.folder)))
