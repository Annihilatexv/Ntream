"""Offline generated QR fixtures. No real shares or credentials."""
from pathlib import Path
import subprocess
import tempfile
import qrcode
from PIL import Image
root=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as temp:
    work=Path(temp)
    image=qrcode.make("https://pan.quark.cn/s/fixture-example?pwd=TEST#example").convert("RGB")
    for ext in ("png","jpg","webp"):
        image.save(work / ("share."+ext))
    for name,text in (("other","https://example.invalid/"),("fake","https://pan.quark.cn.evil.example/s/example")):
        qrcode.make(text).convert("RGB").save(work / (name+".png"))
    Image.new("RGB",(320,320),"white").save(work / "blank.png")
    dense=qrcode.make("https://pan.baidu.com/s/fixture-1234567890123456?pwd=TEST").convert("RGB")
    dense.resize((150,150),Image.Resampling.NEAREST).save(work/"dense.png")
    objects=[]
    for name in ("quirc","identify","decode","version_db"):
        obj=work / (name+".o")
        subprocess.run(["cc","-O2","-std=c99","-I"+str(root/"third_party/quirc"),str(root/("third_party/quirc/"+name+".c")),"-c","-o",str(obj)],check=True)
        objects.append(str(obj))
    binary=work/"qr-test"
    subprocess.run(["c++","-std=c++17","-O2","-Wall","-Wextra","-pthread",
        "-I"+str(root/"core/include"),"-I"+str(root/"app/source"),"-I"+str(root/"third_party"),
        str(root/"app/source/qr.cpp"),str(root/"app/source/cover.cpp"),str(root/"core/source/share_link.cpp"),
        str(root/"core/source/http.cpp"),str(root/"tests/qr_test.cpp"),*objects,"-lm","-o",str(binary)]
        +subprocess.check_output(["pkg-config","--cflags","--libs","libcurl","libwebp"],text=True).split(),check=True)
    subprocess.run([str(binary),str(work)],check=True)
