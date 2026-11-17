"""Local masked DeepL key entry. No network calls and no credential logging."""

import argparse
import json
import os
from pathlib import Path
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PRIVATE = ROOT / "build" / "translation-context"
KEY = PRIVATE / "credentials" / "deepl-api-key.local.txt"


def checked_path(path, expected=None):
    path = Path(path).absolute()
    if not path.resolve().is_relative_to(PRIVATE.resolve()) or PRIVATE.resolve() != PRIVATE.absolute():
        raise ValueError("Only the private translation-context directory is supported.")
    for parent in (path, *path.parents):
        if parent == ROOT:
            break
        if parent.is_symlink() or (hasattr(parent, "is_junction") and parent.is_junction()):
            raise ValueError("Linked credential paths are unsupported.")
    if expected is not None and path != expected:
        raise ValueError("Credential location is fixed.")
    return path


def save_key(config_path, key, confirmed, replace=False):
    """Save only a manually provided key; never load an existing credential."""
    config_path = checked_path(config_path)
    key_path = checked_path(KEY, KEY)
    if config_path.parent != PRIVATE.absolute() or config_path.suffix != ".json":
        raise ValueError("Select a JSON configuration directly inside translation-context.")
    if confirmed is not True:
        raise ValueError("Confirm that free API quota is available without a paid upgrade.")
    if not isinstance(key, str) or not 16 <= len(key) <= 256 or not key.isascii() or any(c.isspace() or ord(c) < 33 or ord(c) > 126 for c in key):
        raise ValueError("Enter a valid single-line key.")
    config = json.loads(config_path.read_text(encoding="utf-8-sig"))
    if config.get("provider_kind") != "deepl":
        raise ValueError("Select an explicit DeepL configuration.")
    key_path.parent.mkdir(parents=True, exist_ok=True)
    checked_path(key_path, KEY)
    if key_path.exists() and not replace:
        raise FileExistsError("An existing key requires explicit replacement.")
    # Restrictive mode is effective on POSIX; Windows inherits the user's private
    # workspace ACL. No claims about ACL hardening or encrypted storage are made.
    descriptor, temporary = tempfile.mkstemp(prefix=".key-", dir=key_path.parent)
    config_temporary = None
    try:
        os.chmod(temporary, 0o600)
        with os.fdopen(descriptor, "w", encoding="ascii", newline="\n") as stream:
            stream.write(key + "\n")
        if replace:
            os.replace(temporary, key_path)
        else:
            # Hard-link publication is exclusive, including against a racing writer.
            os.link(temporary, key_path)
            os.unlink(temporary)
        config["key_file"] = str(key_path)
        config["developer_trial_confirmed"] = True
        descriptor, config_temporary = tempfile.mkstemp(prefix=".config-", dir=config_path.parent)
        with os.fdopen(descriptor, "w", encoding="utf-8", newline="\n") as stream:
            json.dump(config, stream, indent=2)
            stream.write("\n")
        os.replace(config_temporary, config_path)
    finally:
        for candidate in (temporary, config_temporary):
            if candidate and os.path.exists(candidate):
                os.unlink(candidate)


def run_dialog(config_path):
    import tkinter as tk
    from tkinter import ttk
    checked_path(config_path)
    window = tk.Tk()
    window.title("DeepL API anahtarını yerel kaydet")
    body = ttk.Frame(window, padding=20)
    body.pack(fill="both", expand=True)
    ttk.Label(body, text="Anahtarı buraya elle yapıştırın. Mevcut anahtar gösterilmez.\n"
              "Yalnızca onayladığınız İngilizce metin ve önceki onaylı kaynaklar DeepL'e gönderilir; görüntü gönderilmez.\n"
              "DeepL hesabınızdaki ücretsiz API kotasını doğrulayın; planınızdaki limit geçerlidir, ücretli yükseltme yapılmaz.\n"
              "Bu onay API planınızın veya kotanızın teknik doğrulaması değildir.\n"
              "Anahtar yalnızca bu projenin yok sayılan build klasöründe düz metin olarak saklanır.",
              wraplength=570).pack(anchor="w")
    entry = ttk.Entry(body, show="*", width=65)
    entry.pack(fill="x", pady=12)
    confirmed = tk.BooleanVar(value=False)
    replace = tk.BooleanVar(value=False)
    ttk.Checkbutton(body, text="DeepL hesabımda ücretsiz API kotası bulunduğunu ve ücretli yükseltme yapmadığımı doğruluyorum.", variable=confirmed).pack(anchor="w")
    ttk.Checkbutton(body, text="Varsa mevcut yerel anahtarı değiştirmeyi onaylıyorum.", variable=replace).pack(anchor="w")
    status = tk.StringVar()
    ttk.Label(body, textvariable=status).pack(anchor="w", pady=8)

    def save():
        try:
            save_key(config_path, entry.get(), confirmed.get(), replace.get())
        except (ValueError, OSError, TypeError, KeyError):
            status.set("Kaydedilemedi. Projeyi, onayları ve anahtar biçimini kontrol edin.")
            return
        entry.delete(0, "end")
        status.set("Anahtar yerel kaydedildi. API çağrısı yapılmadı.")
    ttk.Button(body, text="Yerel kaydet", command=save).pack(anchor="e")
    window.mainloop()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config", required=True, type=Path)
    args = parser.parse_args()
    try:
        run_dialog(args.config)
    except (ValueError, OSError):
        print("Local key setup could not start; check the private DeepL configuration.")
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
