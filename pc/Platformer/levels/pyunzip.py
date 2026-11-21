import zlib
open("out.xml", "wb").write(zlib.decompress(open("FFLINE_0.JEF", "rb").read()))
