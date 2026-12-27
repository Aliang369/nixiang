import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
names = [i.filename for i in z.infolist()]
assert "classes4.dex" in names, "classes4 missing"
assert "assets/starry_guard_pin.json" in names, "pin missing"
assert "lib/arm64-v8a/libstarryguard.so" in names, "guard so missing"
arsc = z.getinfo("resources.arsc")
assert arsc.compress_type == 0, "resources.arsc must be STORED"
print("structure ok: entries=%d" % len(names))
