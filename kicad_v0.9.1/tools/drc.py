import pcbnew,sys,re,collections
b=pcbnew.LoadBoard(sys.argv[1])
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
pcbnew.WriteDRCReport(b,sys.argv[2],pcbnew.EDA_UNITS_MILLIMETRES,True)
t=open(sys.argv[2]).read()
print(collections.Counter(re.findall(r'^\[(\w+)\]',t,re.M)))
print(re.findall(r'\*\* Found.*',t))
