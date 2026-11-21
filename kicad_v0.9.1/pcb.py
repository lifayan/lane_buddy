import os, sys
import pcbnew
sys.path.insert(0, os.path.dirname(__file__))
from design import C, STD, BOARD_W, BOARD_H, CORNER_R, LCD_X, BAT_X, HOLD_DOWN, STRIP_X, BRIDGE_Y, MOUSE_BITES
import design as _d
BOARD_L = getattr(_d, 'BOARD_L', BOARD_W)

OUT = sys.argv[1]
MM = pcbnew.FromMM
OX, OY = 100.0, 100.0          # board origin offset on the sheet
BW, BH = BOARD_W, BOARD_H
P = lambda x, y: pcbnew.VECTOR2I(MM(OX + x), MM(OY + y))

b = pcbnew.BOARD()
b.SetCopperLayerCount(4)
ds = b.GetDesignSettings()
ds.SetBoardThickness(MM(0.6))
ds.m_TrackMinWidth = MM(0.09)
ds.m_MinClearance = MM(0.09)
ds.m_ViasMinSize = MM(0.35)
ds.m_MinThroughDrill = MM(0.2)
ds.m_CopperEdgeClearance = MM(0.15)
nc = ds.m_NetSettings.m_DefaultNetClass
nc.SetClearance(MM(0.1)); nc.SetTrackWidth(MM(0.1)); nc.SetViaDiameter(MM(0.4)); nc.SetViaDrill(MM(0.2))

def shape_rect(layer, x0, y0, x1, y1, width=0.1):
    s = pcbnew.PCB_SHAPE(b)
    s.SetShape(pcbnew.SHAPE_T_RECT)
    s.SetStart(P(x0, y0)); s.SetEnd(P(x1, y1))
    s.SetLayer(layer); s.SetWidth(MM(width))
    b.Add(s)

def text(layer, x, y, msg, size=0.6, mirror=False, th=0.08):
    t = pcbnew.PCB_TEXT(b)
    t.SetText(msg); t.SetPosition(P(x, y)); t.SetLayer(layer)
    t.SetTextSize(pcbnew.VECTOR2I(MM(size), MM(size))); t.SetTextThickness(MM(th))
    t.SetMirrored(mirror)
    b.Add(t)

R = CORNER_R
def seg(x0, y0, x1, y1):
    s = pcbnew.PCB_SHAPE(b); s.SetShape(pcbnew.SHAPE_T_SEGMENT)
    s.SetStart(P(x0, y0)); s.SetEnd(P(x1, y1)); s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(MM(0.05)); b.Add(s)
def arc(cx, cy, sx, sy, ang):
    s = pcbnew.PCB_SHAPE(b); s.SetShape(pcbnew.SHAPE_T_ARC)
    s.SetCenter(P(cx, cy)); s.SetStart(P(sx, sy)); s.SetArcAngleAndEnd(pcbnew.EDA_ANGLE(ang, pcbnew.DEGREES_T))
    s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(MM(0.05)); b.Add(s)
if STRIP_X is None:
    # v0.7: one board, no snap-off strip; BOARD_L long, R2 corners
    SX0 = SX1 = BOARD_L
    seg(R, 0, SX1 - R, 0); arc(SX1 - R, R, SX1 - R, 0, 90); seg(SX1, R, SX1, BH - R)
    arc(SX1 - R, BH - R, SX1, BH - R, 90); seg(SX1 - R, BH, R, BH)
    seg(0, BH - R, 0, R); arc(R, BH - R, R, BH, 90); arc(R, R, 0, R, 90)
else:
    # main board (33 x 12.5, R2) joined at x=BW by a bridge to the snap-off test strip (square inner corners, R1 outer)
    SX0, SX1 = STRIP_X; BY0, BY1 = BRIDGE_Y; r1 = 1.0
    seg(R, 0, BW - R, 0); arc(BW - R, R, BW - R, 0, 90)
    seg(BW, R, BW, BY0); seg(BW, BY0, SX0, BY0); seg(SX0, BY0, SX0, 0)
    seg(SX0, 0, SX1 - r1, 0); arc(SX1 - r1, r1, SX1 - r1, 0, 90); seg(SX1, r1, SX1, BH - r1)
    arc(SX1 - r1, BH - r1, SX1, BH - r1, 90); seg(SX1 - r1, BH, SX0, BH)
    seg(SX0, BH, SX0, BY1); seg(SX0, BY1, BW, BY1); seg(BW, BY1, BW, BH - R)
    arc(BW - R, BH - R, BW, BH - R, 90); seg(BW - R, BH, R, BH)
    seg(0, BH - R, 0, R); arc(R, BH - R, R, BH, 90); arc(R, R, 0, R, 90)
# mouse bites: NPTH holes in the bridge, on the strip side, leaving a channel in the middle for the traces
for hx, hy in MOUSE_BITES:
    h = pcbnew.FOOTPRINT(b); h.SetReference('MB'); h.Reference().SetVisible(False); h.Value().SetVisible(False)
    pd = pcbnew.PAD(h); pd.SetAttribute(pcbnew.PAD_ATTRIB_NPTH); pd.SetShape(pcbnew.PAD_SHAPE_CIRCLE)
    pd.SetSize(pcbnew.VECTOR2I(MM(0.5), MM(0.5))); pd.SetDrillSize(pcbnew.VECTOR2I(MM(0.5), MM(0.5)))
    pd.SetLayerSet(pd.UnplatedHoleMask()); h.Add(pd); h.SetPosition(P(hx, hy)); h.SetBoardOnly(True); b.Add(h)

# nets
nets = {}
for c in C:
    for _, _, net in c['pins']:
        if net and net not in nets:
            ni = pcbnew.NETINFO_ITEM(b, net)
            b.Add(ni)
            nets[net] = ni

# footprints
for c in C:
    lib, name = c['fp']
    path = os.path.join(OUT, 'swim.pretty') if lib == 'swim' else os.path.join(STD, lib + '.pretty')
    fp = pcbnew.FootprintLoad(path, name)
    assert fp is not None, (lib, name)
    fp.SetFPID(pcbnew.LIB_ID(lib, name))
    fp.SetReference(c['ref']); fp.SetValue(c['value'])
    x, y, rot = c['pos']
    fp.SetPosition(P(x, y))
    fp.SetOrientationDegrees(rot)
    pinnet = {str(n): net for n, _, net in c['pins']}
    for pad in fp.Pads():
        net = pinnet.get(pad.GetNumber())
        if net:
            pad.SetNet(nets[net])
    fp.Reference().SetTextSize(pcbnew.VECTOR2I(MM(0.4), MM(0.4)))
    fp.Reference().SetTextThickness(MM(0.06))
    b.Add(fp)
    if c['side'] == 'B':
        fp.Flip(P(x, y), False)

# antenna no-copper rule area: module antenna end at board edge x=0, 2.9mm deep, 5.0mm wide centred on module
ay = BH / 2
z = pcbnew.ZONE(b)
z.SetIsRuleArea(True)
z.SetDoNotAllowCopperPour(True); z.SetDoNotAllowTracks(True); z.SetDoNotAllowVias(True)
z.SetDoNotAllowPads(True); z.SetDoNotAllowFootprints(False)
ls = pcbnew.LSET()
for L in (pcbnew.F_Cu, pcbnew.In1_Cu, pcbnew.In2_Cu, pcbnew.B_Cu): ls.AddLayer(L)
z.SetLayerSet(ls)
z.SetZoneName('ANTENNA_KEEPOUT')
ol = z.Outline(); ol.NewOutline()
for px, py in [(0, ay - 2.5), (2.9, ay - 2.5), (2.9, ay + 2.5), (0, ay + 2.5)]:
    ol.Append(MM(OX + px), MM(OY + py))
b.Add(z)

# solid GND plane on In1.Cu (L2) + GND pours on outer layers
gnd = nets['GND']
for layer, prio in [(pcbnew.In1_Cu, 0), (pcbnew.F_Cu, 0), (pcbnew.B_Cu, 0)]:
    gz = pcbnew.ZONE(b)
    gz.SetLayer(layer); gz.SetNet(gnd); gz.SetAssignedPriority(prio)
    gz.SetLocalClearance(MM(0.15)); gz.SetMinThickness(MM(0.1))
    gz.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
    o = gz.Outline(); o.NewOutline()
    for px, py in [(0.2, 0.2), (SX1 - 0.2, 0.2), (SX1 - 0.2, BH - 0.2), (0.2, BH - 0.2)]:
        o.Append(MM(OX + px), MM(OY + py))
    b.Add(gz)

# mechanical reference outlines (v0.9: case s5 frame; KiCad y = 14.5 - board Y)
shape_rect(pcbnew.F_Fab, LCD_X[0], BH / 2 - 7.0, LCD_X[1], BH / 2 + 7.0)          # Sharp LS011B7DH03 glass 32 x 14
text(pcbnew.F_Fab, 16.0, -0.6, 'LS011B7DH03 glass 32x14 above (parts <=1.5 high)', 0.4)
shape_rect(pcbnew.F_Fab, 23.75, BH / 2 - 4.75, BOARD_L, BH / 2 + 4.75)            # folded FPC band, parts <=0.9
text(pcbnew.F_Fab, 28.3, BH / 2 - 4.25, 'FPC band <=0.9', 0.35)
shape_rect(pcbnew.B_Fab, BAT_X[0], BH / 2 - 6.0, BAT_X[1], BH / 2 + 6.0)          # battery 401225 under the board
text(pcbnew.B_Fab, sum(BAT_X) / 2, BH + 0.6, 'BATTERY 401225 (25x12x4) under the board', 0.4, True)
shape_rect(pcbnew.B_Fab, 28.7, BH / 2 - 5.5, 32.7, BH / 2 + 5.5)                  # bar motor 4 x 11 under the board
text(pcbnew.Cmts_User, 1.45, -0.9, 'ANT', 0.5)
text(pcbnew.Cmts_User, 17.0, BH + 1.2, 'side FPC J2 / key side (-Y)', 0.4)
# case ledges under the board edge: no parts on the bottom here (rule areas on B.Cu: no pads, no footprints)
for i, (x0, y0, x1, y1) in enumerate([(5.5, 0, 7.5, 0.75), (25.5, 0, 27.5, 0.75), (5.5, BH - 0.75, 7.5, BH),
                                      (25.5, BH - 0.75, 27.5, BH)]):
    lz = pcbnew.ZONE(b); lz.SetIsRuleArea(True)
    lz.SetDoNotAllowCopperPour(False); lz.SetDoNotAllowTracks(False); lz.SetDoNotAllowVias(False)
    lz.SetDoNotAllowPads(True); lz.SetDoNotAllowFootprints(True)
    lls = pcbnew.LSET(); lls.AddLayer(pcbnew.B_Cu); lz.SetLayerSet(lls)
    lz.SetZoneName('CASE_LEDGE_%d' % (i + 1))
    o = lz.Outline(); o.NewOutline()
    for px, py in [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]:
        o.Append(MM(OX + px), MM(OY + py))
    b.Add(lz)
# test point labels on the bottom silk
for c in C:
    lab = getattr(_d, 'TP_LABEL', {}).get(c['ref'])
    if lab:
        x, y, _ = c['pos']
        text(pcbnew.B_SilkS, x, y - 1.4 if y < BH / 2 else y + 1.4, lab, 0.8, True, 0.15)
        [f for f in b.GetFootprints() if f.GetReference() == c['ref']][0].Reference().SetVisible(False)
for ref, labs in [('J3', ('B+', 'B-')), ('M1', ('M+', 'M-'))]:
    c = [c for c in C if c['ref'] == ref][0]
    x, y, _ = c['pos']
    f = [f for f in b.GetFootprints() if f.GetReference() == ref][0]
    for pd in f.Pads():                      # label next to the real pad (bottom footprints are flipped)
        py = pcbnew.ToMM(pd.GetPosition().y) - OY
        text(pcbnew.B_SilkS, x, py + (1.2 if py > y else -1.2), labs[int(pd.GetNumber()) - 1], 0.8, True, 0.15)
    f.Reference().SetVisible(False)

out = os.path.join(OUT, 'swim.kicad_pcb')
pcbnew.SaveBoard(out, b)
b2 = pcbnew.LoadBoard(out)
pcbnew.ZONE_FILLER(b2).Fill(b2.Zones())
pcbnew.SaveBoard(out, b2)
print('saved', out, 'footprints', len(b.GetFootprints()), 'nets', len(nets))
