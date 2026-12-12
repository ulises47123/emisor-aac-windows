"""Convierte la guía de uso (Markdown) en una página HTML que se abre sin internet.

Uso: python herramientas/guia_a_html.py docs/GUIA_DE_USO.md dist/docs/GUIA_DE_USO.html
Necesita el paquete "markdown" (pip install markdown).
"""
import sys
from pathlib import Path

import markdown

ESTILO = """
body { font-family: "Segoe UI", sans-serif; max-width: 820px; margin: 2em auto; padding: 0 1em;
       color: #1f1f24; line-height: 1.55; }
h1 { color: #6d3fe0; } h2 { border-bottom: 2px solid #e6dcff; padding-bottom: .2em; margin-top: 1.8em; }
code { background: #f1effa; padding: .1em .35em; border-radius: 4px; }
table { border-collapse: collapse; } td, th { border: 1px solid #ddd; padding: .4em .7em; }
img { max-width: 100%; border: 1px solid #ddd; border-radius: 6px; }
blockquote { border-left: 4px solid #8b5cf6; margin-left: 0; padding-left: 1em; color: #444; }
"""


def main() -> None:
    origen, destino = Path(sys.argv[1]), Path(sys.argv[2])
    cuerpo = markdown.markdown(origen.read_text(encoding="utf-8"), extensions=["tables"])
    destino.parent.mkdir(parents=True, exist_ok=True)
    destino.write_text(
        "<!DOCTYPE html><html lang='es'><head><meta charset='utf-8'><title>Emisor AAC - Guía de uso</title>"
        f"<style>{ESTILO}</style></head><body>{cuerpo}</body></html>",
        encoding="utf-8",
    )
    print(f"Guía en HTML: {destino}")


if __name__ == "__main__":
    main()
