import os, sys, uuid, math
sys.path.insert(0, os.path.dirname(__file__))
from design import C, STD

OUT = sys.argv[1]
os.makedirs(OUT, exist_ok=True)
FPDIR = os.path.join(OUT, 'swim.pretty')
os.makedirs(FPDIR, exist_ok=True)
U = lambda: str(uuid.uuid4())
F = lambda v: f'{v:.4f}'.rstrip('0').rstrip('.')

# ---------------- custom footprints ----------------
def fp_file(name, pads, crt, fab=None, descr='', paste=True):
    s = [f'(footprint "{name}" (version 20221018) (generator pcbnew) (layer "F.Cu")',
         f'  (descr "{descr}") (attr smd)',
         f'  (fp_text reference "REF**" (at 0 {F(-crt[1]/2-0.8)}) (layer "F.SilkS") (effects (font (size 0.6 0.6) (thickness 0.1))))',
         f'  (fp_text value "{name}" (at 0 {F(crt[1]/2+0.8)}) (layer "F.Fab") (effects (font (size 0.6 0.6) (thickness 0.1))))']
    w, h = crt
    s.append(f'  (fp_rect (start {F(-w/2)} {F(-h/2)}) (end {F(w/2)} {F(h/2)}) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))')
    fw, fh = fab or (w - 0.2, h - 0.2)
    s.append(f'  (fp_rect (start {F(-fw/2)} {F(-fh/2)}) (end {F(fw/2)} {F(fh/2)}) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))')
    for num, x, y, pw, ph in pads:
        s.append(f'  (pad "{num}" smd roundrect (at {F(x)} {F(y)}) (size {F(pw)} {F(ph)}) (layers "F.Cu"{' "F.Paste"' if paste else ''} "F.Mask") (roundrect_rratio 0.15))')
    s.append(')')
    open(os.path.join(FPDIR, name + '.kicad_mod'), 'w').write('\n'.join(s) + '\n')

# AN54LV-15, Raytac spec v1.1 p.8; datasheet frame origin bottom-left, y up; footprint origin = module centre
pads = []
def dpad(num, x, y, pw, ph):
    pads.append((num, x - 3.2, -(y - 4.2), pw, ph))
oy = [5.15, 4.6, 4.05, 3.5, 2.95, 2.4, 1.85, 1.3]
iy = [4.875, 4.325, 3.775, 3.225, 2.675, 2.125]
ty = [8.05, 7.5, 6.95, 6.4, 5.85]
for n, y in zip([1, 3, 5, 7, 9, 11, 13, 14], oy): dpad(n, 0.24, y, 0.48, 0.3)
for n, y in zip([2, 4, 6, 8, 10, 12], iy): dpad(n, 1.25, y, 0.5, 0.3)
for n, y in zip([45, 43, 41, 39, 37, 35, 33, 32], oy): dpad(n, 6.16, y, 0.48, 0.3)
for n, y in zip([44, 42, 40, 38, 36, 34], iy): dpad(n, 5.15, y, 0.5, 0.3)
for n, x in zip([17, 19, 21, 23, 25, 27, 29], [1.55, 2.1, 2.65, 3.2, 3.75, 4.3, 4.85]): dpad(n, x, 1.3, 0.3, 0.5)
for n, x in zip([15, 16, 18, 20, 22, 24, 26, 28, 30, 31],
                [0.725, 1.275, 1.825, 2.375, 2.925, 3.475, 4.025, 4.575, 5.125, 5.675]): dpad(n, x, 0.25, 0.3, 0.5)
for n, y in zip([51, 52, 53, 54, 55], ty): dpad(n, 0.23, y, 0.46, 0.3)
for n, y in zip([50, 49, 48, 47, 46], ty): dpad(n, 6.17, y, 0.46, 0.3)
assert len(pads) == 55
fp_file('Raytac_AN54LV-15', pads, (6.6, 8.6), (6.4, 8.4),
        'Raytac AN54LV-15 nRF54L15 module, 8.4x6.4mm, pads per spec v1.1 p.8; antenna end at -Y, keep 5.0x2.9mm no-copper under antenna')
fp_file('LCD_Hotbar_6P_P0.8', [(i + 1, 0, (i - 2.5) * 0.8, 1.5, 0.5) for i in range(6)], (1.7, 5.4), (1.6, 5.2),
        'Segment LCD FPC hot-bar pads, 6P 0.8mm pitch (pin order TBD with LCD vendor)')
fp_file('TFT_FPC_Solder_13P_P0.7', [(i + 1, 0, (i - 6) * 0.7, 2.4, 0.4) for i in range(13)], (2.8, 9.4), (2.4, 12.4),
        'Wisevision N096-1608TBBIG11-H13 solder-type FPC tail, 13P 0.7mm (fingers 0.35 x 2), pin 1 at -Y; Fab = 12.4mm tail width')
fp_file('FPC_Pads_5P_P1.0', [(i + 1, (i - 2) * 1.0, 0, 0.6, 1.2) for i in range(5)], (5.4, 1.6), (5.2, 1.4),
        'Side L-shaped FPC solder pads, 5P 1.0mm pitch')
fp_file('ABLIC_SNT-6A', [(1, -0.94, -0.5, 0.52, 0.3), (2, -0.94, 0, 0.52, 0.3), (3, -0.94, 0.5, 0.52, 0.3),
                         (4, 0.94, 0.5, 0.52, 0.3), (5, 0.94, 0, 0.52, 0.3), (6, 0.94, -0.5, 0.52, 0.3)],
        (2.7, 1.8), (1.57, 1.2), 'ABLIC SNT-6A land per PG006-A-L-SD-4.1 (S-82M1A datasheet Rev.1.4): pads 0.30x0.52, pitch 0.5, 1.36 between rows')
fp_file('Battery_Tab_Pads', [(1, 0, -2.2, 2.0, 3.0), (2, 0, 2.2, 2.0, 3.0)], (2.4, 7.8), (2.2, 7.6),
        'Battery tab solder pads B+ / B-, adjust to cell tab drawing')
fp_file('Motor_Contact_Pads', [(1, -1.35, 0, 2.1, 3.4), (2, 1.35, 0, 2.1, 3.4)], (5.0, 3.6), (4.6, 3.0),
        'Gold contact pads (no paste) for LCM04084521-B1 spring tips; motor sits in a case-floor pocket, not soldered', paste=False)
fp_file('Motor_LCM0408_Spring', [(1, -1.35, 0, 1.9, 3.0), (2, 1.35, 0, 1.9, 3.0)], (5.1, 3.5), (4.6, 3.0),
        'LCM04084521-B1 spring-contact pads 3x1.9, gap 0.8 (spec p.8, pcb/ref); body 4.5x8.6 + weight, back end 2.8 before pads')
# Amphenol FCI 59453-081110ECHLF (SFVL, 8P 0.5mm, bottom contact, 0.2mm FPC), drawing 59453 rev G sheet 5
# "recommended PCB layout": signal pads 0.3x1.4 at 0.5 pitch, fixing tabs 0.52x1.0, C = 5.5 across the tabs,
# tab bottom 2.65 below the signal-pad top edge, housing ends 1.65 below that. Origin = tab centre line;
# solder tails at -Y, FPC enters from +Y.
fp_file('Amphenol_59453-081110ECHLF',
        [(i + 1, -1.75 + 0.5 * i, -1.45, 0.3, 1.4) for i in range(8)] +
        [('MP', -2.49, 0, 0.52, 1.0), ('MP', 2.49, 0, 0.52, 1.0)],
        (6.0, 4.8), (5.5, 4.3),
        'Amphenol FCI 59453-081110ECHLF FPC 8P 0.5mm bottom contact, per drawing 59453 rev G sheet 5; tails -Y, FPC enters +Y')
fp_file('Motor_4x8_SMD_Placeholder', [(1, -3.0, 0, 1.2, 1.6), (2, 3.0, 0, 1.2, 1.6)], (9.2, 4.8), (8.0, 4.5),
        'PLACEHOLDER pads for LEADER LCM04084521-B1, verify with LCSC C2992359 drawing')

# ---- v0.9 footprints ----
# Hirose FH34SRJ-10S-0.5SH(50) (LCSC C324723), datasheet p.4 recommended pattern: signal pads 0.3x0.8 at 0.5,
# B=4.5 (contact 1 at +X), fixing pads 0.4x0.8 (E=6.1, F=6.9 -> centres +-3.25), 3.3 between the rows.
# Origin midway between the rows; solder tails at -Y (actuator side), FPC enters from +Y.
fp_file('Hirose_FH34SRJ-10S-0.5SH',
        [(i + 1, 2.25 - 0.5 * i, -2.05, 0.3, 0.8) for i in range(10)] + [('MP', -3.25, 2.05, 0.4, 0.8), ('MP', 3.25, 2.05, 0.4, 0.8)],
        (7.4, 5.1), (7.0, 3.8),
        'Hirose FH34SRJ-10S-0.5SH(50) 0.5mm 10P back-flip, top+bottom contact, 1.0mm high; tails -Y, FPC enters +Y; contact 1 at +X')
fp_file('FPC_Pads_2P_P2.0', [(1, -1.0, 0, 1.0, 0.9), (2, 1.0, 0, 1.0, 0.9)], (3.2, 1.3), (3.0, 1.1),
        'Side FPC solder pads 2P 2.0mm (charging contacts only, v0.9), hand-soldered on the bottom at the -Y edge', paste=False)
fp_file('FPC_Pads_3P_P2.0', [(3, -2.0, 0, 1.0, 0.6), (1, 0, 0, 1.0, 0.6), (2, 2.0, 0, 1.0, 0.6)], (5.2, 1.0), (5.0, 0.8),
        'Side FPC solder pads 3P 2.0mm (3 SW, 1 +5V, 2 GND; v0.9 s5b), hand-soldered on the bottom at the -Y edge; 0.6 in Y so the FPC stays clear of the battery', paste=False)
fp_file('Wire_Pads_2P', [(1, 0, -1.2, 1.6, 1.4), (2, 0, 1.2, 1.6, 1.4)], (1.8, 4.0), (1.6, 3.8),
        'Hand-solder pads for the battery leads (bottom side, v0.9)', paste=False)
fp_file('Motor_Lead_Pads', [(1, 0, -1.2, 1.6, 1.4), (2, 0, 1.2, 1.6, 1.4)], (1.8, 4.0), (1.6, 3.8),
        'Hand-solder pads for the bar motor leads (bottom side)', paste=False)
# C&K PTS841 (ESD, pegs) side-actuated tact switch, datasheet B-50 land: pads 1.2x0.9 (5.2 outer, 2.8 inner,
# rows +-0.75), ESD pad 0.8x0.5 at 1.7 on the actuator side, 2x NPTH 0.8 at +-0.9. Actuator faces -Y; tip 2.15 from origin.
_s = ['(footprint "CK_PTS841_ESD_Peg" (version 20221018) (generator pcbnew) (layer "F.Cu")',
      '  (descr "C&K PTS841 ESD GKP SMTR LFS side-actuated tact switch; actuator at -Y, tip 2.15 from origin") (attr smd)',
      '  (fp_text reference "REF**" (at 0 2.6) (layer "F.SilkS") (effects (font (size 0.6 0.6) (thickness 0.1))))',
      '  (fp_text value "PTS841" (at 0 3.4) (layer "F.Fab") (effects (font (size 0.6 0.6) (thickness 0.1))))',
      '  (fp_rect (start -2.75 -2.3) (end 2.75 1.65) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))',
      '  (fp_rect (start -1.75 -1.45) (end 1.75 1.45) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))',
      '  (fp_rect (start -0.8 -2.15) (end 0.8 -1.45) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))']
for num, x, y in [(1, 2.0, 0.75), (2, -2.0, 0.75), (3, 2.0, -0.75), (4, -2.0, -0.75)]:
    _s.append(f'  (pad "{num}" smd roundrect (at {x} {y}) (size 1.2 0.9) (layers "F.Cu" "F.Paste" "F.Mask") (roundrect_rratio 0.15))')
_s.append('  (pad "5" smd roundrect (at 0 -1.75) (size 0.8 0.4) (layers "F.Cu" "F.Paste" "F.Mask") (roundrect_rratio 0.15))')  # trimmed 0.1 on the peg side: 0.25 to the NPTH
for y in (-0.9, 0.9):
    _s.append(f'  (pad "" np_thru_hole circle (at 0 {y}) (size 0.8 0.8) (drill 0.8) (layers "*.Cu" "*.Mask"))')
_s.append(')')
open(os.path.join(FPDIR, 'CK_PTS841_ESD_Peg.kicad_mod'), 'w').write('\n'.join(_s) + '\n')

# ---------------- symbol library + schematic ----------------
def sym_name(c):
    if len(c['pins']) == 2 and c['ref'][0] in 'RCLYD' or c['ref'].startswith('TH'):
        return 'PASSIVE2'
    if c['ref'].startswith('TP'):
        return 'TESTPOINT'
    return 'SYM_' + c['value'].split()[0].replace('/', '_').replace('(', '').replace(')', '').replace('.', '_')

symdefs = {}
def symbol_geometry(c):
    pins = c['pins']
    n = len(pins)
    if n == 1:
        return [(pins[0], -5.08, 0, 0)], 2.54, 2.54
    left = pins[:math.ceil(n / 2)]
    right = pins[math.ceil(n / 2):]
    rows = max(len(left), len(right))
    h = rows * 2.54 + 2.54
    w = 15.24 if n > 2 else 5.08
    geo = []
    top = (rows - 1) * 2.54 / 2
    top = round(top / 1.27) * 1.27
    for i, p in enumerate(left):
        geo.append((p, -w / 2 - 2.54, top - i * 2.54, 0))
    for i, p in enumerate(right):
        geo.append((p, w / 2 + 2.54, top - i * 2.54, 180))
    return geo, w, h

def sym_def(name, c, geo, w, h, prefix):
    hide = '(pin_names hide) ' if name in ('PASSIVE2', 'TESTPOINT') else '(pin_names (offset 0.508)) '
    s = [f'(symbol "{prefix}{name}" {hide}(in_bom yes) (on_board yes)',
         f'  (property "Reference" "{c["ref"].rstrip("0123456789")}" (at 0 {F(h/2+1.27)} 0) (effects (font (size 1.27 1.27))))',
         f'  (property "Value" "{name}" (at 0 {F(-h/2-1.27)} 0) (effects (font (size 1.27 1.27))))',
         f'  (property "Footprint" "" (at 0 0 0) (effects (font (size 1.27 1.27)) hide))',
         f'  (property "Datasheet" "" (at 0 0 0) (effects (font (size 1.27 1.27)) hide))',
         f'  (symbol "{name}_0_1" (rectangle (start {F(-w/2)} {F(h/2)}) (end {F(w/2)} {F(-h/2)}) (stroke (width 0.254) (type default)) (fill (type background))))',
         f'  (symbol "{name}_1_1"']
    for (num, pname, net), x, y, ang in geo:
        s.append(f'    (pin passive line (at {F(x)} {F(y)} {ang}) (length 2.54) (name "{pname}" (effects (font (size 1.0 1.0)))) (number "{num}" (effects (font (size 1.0 1.0)))))')
    s.append('  ))')
    return '\n'.join(s)

ROOT = U()
items = []
lib_entries = {}
X0, Y0 = 30.48, 30.48
col_x, col_y, col_w = X0, Y0, 0
nets_seen = set()
for c in C:
    name = sym_name(c)
    geo, w, h = symbol_geometry(c)
    if name not in lib_entries:
        lib_entries[name] = (c, geo, w, h)
    else:
        # identical symbol must have identical pin set
        pass
    # column layout
    if col_y + h + 10 > 265:
        col_x += col_w + 60.96
        col_y, col_w = Y0, 0
    sx = round(col_x / 2.54) * 2.54
    sy = round((col_y + h / 2) / 2.54) * 2.54
    col_y += h + 10.16
    col_w = max(col_w, w)
    fp = f'{c["fp"][0]}:{c["fp"][1]}'
    pin_uuids = ''.join(f'(pin "{p[0]}" (uuid {U()})) ' for p, *_ in geo)
    items.append(
        f'(symbol (lib_id "swim:{name}") (at {F(sx)} {F(sy)} 0) (unit 1) (in_bom yes) (on_board yes) (dnp {"yes" if c["value"]=="DNP" else "no"})\n'
        f'  (uuid {U()})\n'
        f'  (property "Reference" "{c["ref"]}" (at {F(sx)} {F(sy - h/2 - 1.27)} 0) (effects (font (size 1.27 1.27))))\n'
        f'  (property "Value" "{c["value"]}" (at {F(sx)} {F(sy + h/2 + 1.27)} 0) (effects (font (size 1.27 1.27))))\n'
        f'  (property "Footprint" "{fp}" (at {F(sx)} {F(sy)} 0) (effects (font (size 1.27 1.27)) hide))\n'
        f'  (property "Datasheet" "" (at {F(sx)} {F(sy)} 0) (effects (font (size 1.27 1.27)) hide))\n'
        f'  (property "Note" "{c["note"]}" (at {F(sx)} {F(sy)} 0) (effects (font (size 1.27 1.27)) hide))\n'
        f'  {pin_uuids}\n'
        f'  (instances (project "swim" (path "/{ROOT}" (reference "{c["ref"]}") (unit 1)))))')
    for (num, pname, net), px, py, ang in geo:
        cx, cy = sx + px, sy - py
        if net is None:
            items.append(f'(no_connect (at {F(cx)} {F(cy)}) (uuid {U()}))')
        else:
            la = 180 if ang == 0 else 0
            just = 'right' if la == 180 else 'left'
            items.append(f'(global_label "{net}" (shape passive) (at {F(cx)} {F(cy)} {la}) (fields_autoplaced) '
                         f'(effects (font (size 1.0 1.0)) (justify {just})) (uuid {U()}) '
                         f'(property "Intersheetrefs" "${{INTERSHEET_REFS}}" (at {F(cx)} {F(cy)} 0) (effects (font (size 1.0 1.0)) hide)))')

libsyms_embedded = '\n'.join(sym_def(n, *v, prefix='swim:') for n, v in lib_entries.items())
sch = (f'(kicad_sch (version 20230121) (generator eeschema)\n  (uuid {ROOT})\n  (paper "A3")\n'
       f'  (title_block (title "Swim counter main board") (date "2026-10-18") (rev "0.1") (comment 1 "Generated draft: net labels only, verify all TBD notes"))\n'
       f'  (lib_symbols\n{libsyms_embedded}\n  )\n' + '\n'.join(items) +
       '\n  (sheet_instances (path "/" (page "1")))\n)\n')
open(os.path.join(OUT, 'swim.kicad_sch'), 'w').write(sch)
lib = '(kicad_symbol_lib (version 20220914) (generator kicad_symbol_editor)\n' + \
      '\n'.join(sym_def(n, *v, prefix='') for n, v in lib_entries.items()) + '\n)\n'
open(os.path.join(OUT, 'swim.kicad_sym'), 'w').write(lib)
open(os.path.join(OUT, 'sym-lib-table'), 'w').write(
    '(sym_lib_table\n  (lib (name "swim")(type "KiCad")(uri "${KIPRJMOD}/swim.kicad_sym")(options "")(descr ""))\n)\n')
open(os.path.join(OUT, 'fp-lib-table'), 'w').write(
    '(fp_lib_table\n  (lib (name "swim")(type "KiCad")(uri "${KIPRJMOD}/swim.pretty")(options "")(descr ""))\n)\n')
print('schematic symbols:', len(C), 'lib symbols:', len(lib_entries))
