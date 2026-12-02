using AssetRipper.Primitives;
using LibCpp2IL;
using LibCpp2IL.Metadata;

var cli = Environment.GetCommandLineArgs().Skip(1).ToArray();
if (cli.Length < 3)
{
    Console.Error.WriteLine("usage: Sf3Inspect <il2cpp.so> <global-metadata.dat> <unityVersion> [outDir]");
    return 2;
}
var binPath = cli[0];
var metaPath = cli[1];
var unity = UnityVersion.Parse(cli[2]);
var outDir = cli.Length > 3 ? cli[3] : ".";
Directory.CreateDirectory(outDir);

if (!LibCpp2IlMain.LoadFromFile(binPath, metaPath, unity))
{
    Console.Error.WriteLine("Load failed");
    return 1;
}

var md = LibCpp2IlMain.TheMetadata;
var bin = LibCpp2IlMain.Binary;
Console.WriteLine($"types={md.typeDefs.Length} methods={md.methodDefs.Length}");

using (var sw = new StreamWriter(Path.Combine(outDir, "types_fields.tsv")))
{
    for (int ti = 0; ti < md.typeDefs.Length; ti++)
    {
        var td = md.typeDefs[ti];
        sw.WriteLine($"T\t{ti}\t{td.Token:X8}\t{td.FullName}\t{td.FieldCount}\t{td.MethodCount}\t{td.FirstFieldIdx.Value}\t{td.FirstMethodIdx.Value}\t{td.ParentIndex.Value}\t{(td.IsValueType ? 1 : 0)}");
        var fields = td.Fields;
        if (fields == null) continue;
        var idx = Il2CppVariableWidthIndex<Il2CppTypeDefinition>.MakeTemporaryForFixedWidthUsage(ti);
        for (int fi = 0; fi < fields.Length; fi++)
        {
            var f = fields[fi];
            string ftype = "?";
            try { ftype = f.FieldType?.ToString() ?? "?"; } catch { }
            bool isStatic = false;
            long off = -999;
            try { off = bin.GetFieldOffsetFromIndex(idx, fi, f.FieldIndex, td.IsValueType, isStatic); } catch { }
            sw.WriteLine($"F\t{ti}\t{fi}\t{f.Name}\t{ftype}\t{off}\t{(isStatic ? 1 : 0)}");
        }
    }
}

using (var sw = new StreamWriter(Path.Combine(outDir, "methods.tsv")))
{
    for (int mi = 0; mi < md.methodDefs.Length; mi++)
    {
        var m = md.methodDefs[mi];
        ulong ptr = 0;
        try { ptr = m.MethodPointer; } catch { }
        long raw = -1;
        try { raw = ptr == 0 ? -1 : bin.MapVirtualAddressToRaw(ptr, false); } catch { }
        string ret = "?";
        try { ret = m.ReturnType?.ToString() ?? "?"; } catch { }
        var ps = new List<string>();
        try
        {
            var prms = m.Parameters;
            if (prms != null)
                foreach (var p in prms)
                {
                    try { ps.Add(p.Type?.ToString() ?? "?"); } catch { ps.Add("?"); }
                }
        }
        catch { }
        var tname = "?";
        try { tname = m.DeclaringType?.FullName ?? "?"; } catch { }
        sw.WriteLine($"M\t{mi}\t{m.token:X8}\t{tname}\t{m.Name}\t0x{ptr:X}\t0x{raw:X}\t{m.parameterCount}\t{ret}\t{string.Join("|", ps)}");
    }
}
Console.WriteLine("done");
return 0;
