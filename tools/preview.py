"""Build README images from KURO framebuffers. Requires GCC and Pillow."""
from pathlib import Path
from tempfile import TemporaryDirectory
from subprocess import run, check_output
from PIL import Image

root = Path(__file__).resolve().parents[1]
with TemporaryDirectory() as d:
    binary = Path(d) / "preview"
    parts = sorted((root / "components").iterdir())
    run(["gcc", "-std=c99", "-I" + str(root/"main"), *["-I"+str(p) for p in parts],
         root / "tools/preview.c", *sorted((root/"components").glob("*/*.c")),
         "-lm", "-o", binary], check=True)
    data = check_output([binary])
assert len(data) == 40000
for row, name in enumerate(["seasons", "pages"]):
    sheet = Image.new("L", (860, 224), 224)
    for i in range(4):
        offset = (4*row+i)*5000
        frame = Image.frombytes("1", (200,200), data[offset:offset+5000])
        sheet.paste(frame, (12+i*212,12))
    sheet.resize((1720,448),Image.Resampling.NEAREST).save(root/"docs"/(name+".png"))
