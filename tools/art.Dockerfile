# The image tools/make_art.sh draws the page artwork in: Python with Pillow and resvg, pinned so a
# rebuild draws the same pixels. Pillow 12.3 reads the WOFF2 fonts in fonts/ and their variable axes
# directly; resvg draws Frank himself, who is SVG (tools/frank_parts.py).
FROM python:3.11-slim
RUN pip install --no-cache-dir --root-user-action=ignore pillow==12.3.0 resvg-py==0.6.0
