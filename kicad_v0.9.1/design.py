# Single source of truth: components, pins, nets, footprints, placement.
# Coordinates for placement: board frame, x 0..38 (antenna end at x=0), y 0..11.5, mm.

STD = '/usr/share/kicad/footprints'

# --- AN54LV-15 pin map (Raytac spec v1.1, p.12-16) ---
MODULE_PINS = {
    1: 'GND', 2: 'P0.04', 3: 'P0.03', 4: 'P0.01', 5: 'P0.00', 6: 'P2.10', 7: 'P0.02', 8: 'P2.08',
    9: 'SWDIO', 10: 'P2.05', 11: 'SWDCLK', 12: 'P2.00', 13: 'P2.09', 14: 'P2.04', 15: 'GND',
    16: 'P2.06', 17: 'P2.01', 18: 'P2.07', 19: 'P1.08', 20: 'VDD_NRF', 21: 'P1.07', 22: 'P1.06',
    23: 'P1.05', 24: 'P2.02', 25: 'P1.04', 26: 'P2.03', 27: 'P1.03', 28: 'DCC', 29: 'P1.02',
    30: 'DECD', 31: 'GND', 32: 'P1.01/XL2', 33: 'P1.00/XL1', 34: 'P1.15', 35: 'P1.13', 36: 'P1.14',
    37: 'P1.12', 38: 'P1.09', 39: 'P1.11', 40: 'GND', 41: 'P1.10', 42: 'GND', 43: 'NRESET',
    44: 'GND', 45: 'GND',
}
for n in range(46, 56):
    MODULE_PINS[n] = 'GND'

MODULE_NETS = {
    'GND': 'GND', 'VDD_NRF': 'V1V8', 'DCC': 'NRF_DCC', 'DECD': 'NRF_DECD',
    'SWDIO': 'SWDIO', 'SWDCLK': 'SWDCLK', 'NRESET': 'NRESET',
    'P2.01': 'FLASH_SCK', 'P2.02': 'FLASH_SI', 'P2.04': 'FLASH_SO', 'P2.05': 'FLASH_CS',
    'P1.04': 'IMU_SCK', 'P1.05': 'IMU_SDI', 'P1.06': 'IMU_SDO', 'P1.07': 'IMU_CS',
    'P1.10': 'IMU_INT1', 'P1.11': 'IMU_INT2',
    'P1.08': 'I2C_SCL', 'P1.09': 'I2C_SDA',
    'P0.00': 'PMIC_IRQ', 'P0.01': 'BTN2', 'P0.02': 'LCD_RST', 'P0.03': 'UART_TX', 'P0.04': 'UART_RX',
    'P1.14': 'MOTOR_EN', 'P1.00/XL1': 'XL1', 'P1.01/XL2': 'XL2',
}

# --- nPM1300-QEAA QFN32 pin numbers: checked against nPM1300 PS v1.1 table 35 (2026-10-25); AVSS is the exposed pad ---
NPM_PINS = [  # (number, name, net)
    (1, 'VOUT1', 'V1V8'), (2, 'PVSS1', 'GND'), (3, 'SW1', 'BUCK1_SW'), (4, 'PVDD', 'VSYS'),
    (5, 'SW2', 'BUCK2_SW'), (6, 'PVSS2', 'GND'), (7, 'GPIO0', 'PMIC_IRQ'), (8, 'GPIO1', None),
    (9, 'GPIO2', None), (10, 'GPIO3', None), (11, 'GPIO4', None), (12, 'VDDIO', 'V1V8'),
    (13, 'SDA', 'I2C_SDA'), (14, 'SCL', 'I2C_SCL'), (15, 'SHPHLD', 'BTN1_SHPHLD'), (16, 'VSET2', 'VSET2'),
    (17, 'VSET1', 'VSET1'), (18, 'NTC', 'NTC'), (19, 'VBAT', 'VBAT'), (20, 'VSYS', 'VSYS'),
    (21, 'VBUS', 'VBUS'), (22, 'VBUSOUT', 'VBUSOUT'), (23, 'CC1', None), (24, 'CC2', None),
    (25, 'LED0', 'CHG_LED'), (26, 'LED1', None), (27, 'LED2', None), (28, 'LSIN1', None),
    (29, 'LSOUT1', None), (30, 'LSIN2', None), (31, 'LSOUT2', None), (32, 'VOUT2', 'V3V0'),
    (33, 'EP/AVSS', 'GND'),
]

# --- LSM6DSV16X LGA-14 (checked against DS13510 Rev 2 table 2; 10/11 left open but soldered) ---
IMU_PINS = [
    (1, 'SDO/SA0', 'IMU_SDO'), (2, 'SDx', 'GND'), (3, 'SCx', 'GND'), (4, 'INT1', 'IMU_INT1'),
    (5, 'VDDIO', 'V1V8'), (6, 'GND', 'GND'), (7, 'GND', 'GND'), (8, 'VDD', 'V1V8'),
    (9, 'INT2', 'IMU_INT2'), (10, 'NC/AUX', None), (11, 'NC/AUX', None), (12, 'CS', 'IMU_CS'),
    (13, 'SCL/SPC', 'IMU_SCK'), (14, 'SDA/SDI', 'IMU_SDI'),
]

# --- MX25R6435F / GD25WQ128H 8-pin SPI NOR (standard pinout) ---
FLASH_PINS = [
    (1, 'CS#', 'FLASH_CS'), (2, 'SO', 'FLASH_SO'), (3, 'WP#', 'FLASH_WP'), (4, 'GND', 'GND'),
    (5, 'SI', 'FLASH_SI'), (6, 'SCLK', 'FLASH_SCK'), (7, 'HOLD#', 'FLASH_HOLD'), (8, 'VCC', 'V1V8'),
    (9, 'EP', None),
]

# --- ABLIC S-82M1A SNT-6A (ABLIC CN datasheet table 5) ---
PROT_PINS = [
    (1, 'VINI', 'PROT_VINI'), (2, 'CO', 'PROT_CO'), (3, 'DO', 'PROT_DO'),
    (4, 'VSS', 'BAT-'), (5, 'VDD', 'PROT_VDD'), (6, 'VM', 'PROT_VM'),
]

# --- common-drain dual N-MOS, generic placeholder pinout (verify against chosen part) ---
DMOS_PINS = [
    (1, 'S1', 'BAT-'), (2, 'G1', 'PROT_DO'), (3, 'D', 'PROT_D'),
    (4, 'S2', 'GND'), (5, 'G2', 'PROT_CO'), (6, 'D', 'PROT_D'),
]


def two(a, b):
    return [(1, '1', a), (2, '2', b)]


# Each component: ref, value, symbol pins [(num, name, net)], footprint (lib, name),
# side ('F'/'B'), (x, y, rot), note, lcsc
C = []


def add(ref, value, pins, fp, side, pos, note='', lcsc=''):
    C.append(dict(ref=ref, value=value, pins=pins, fp=fp, side=side, pos=pos, note=note, lcsc=lcsc))


# Module
add('U1', 'AN54LV-15', [(n, MODULE_PINS[n], MODULE_NETS.get(MODULE_PINS[n])) for n in sorted(MODULE_PINS)],
    ('swim', 'Raytac_AN54LV-15'), 'F', (4.2, 5.75, 90), '蓝牙模组；焊盘按 Raytac 规格书 v1.1 第 8 页')
add('C1', '4.7uF', two('V1V8', 'GND'), ('Capacitor_SMD', 'C_0402_1005Metric'), 'F', (10.1, 2.4, 0), 'VDD_NRF 去耦')
add('L1', '4.7uH', two('NRF_DCC', 'NRF_DECD'), ('Inductor_SMD', 'L_0603_1608Metric'), 'F', (10.1, 1.0, 0),
    'nRF DC/DC 电感（规格书第 34 页）；DCC 与 DECD 之间的连接待核 nRF54L15 参考电路')
add('Y1', '32.768kHz', two('XL1', 'XL2'), ('Crystal', 'Crystal_SMD_2012-2Pin_2.0x1.2mm'), 'F', (10.0, 9.4, 0),
    '外接低频晶振（模组未内置）')
add('C2', 'DNP', two('XL1', 'GND'), ('Capacitor_SMD', 'C_0402_1005Metric'), 'F', (9.6, 10.75, 0), '晶振负载电容，按晶振规格选或不贴')
add('C3', 'DNP', two('XL2', 'GND'), ('Capacitor_SMD', 'C_0402_1005Metric'), 'F', (11.5, 10.75, 0), '晶振负载电容，按晶振规格选或不贴')

# LCD hot-bar pads
add('J1', 'LCD_FPC', [(1, 'VDD', 'V1V8'), (2, 'VLCD', 'V3V0'), (3, 'GND', 'GND'), (4, 'SDA', 'I2C_SDA'),
                      (5, 'SCL', 'I2C_SCL'), (6, 'RST', 'LCD_RST')],
    ('swim', 'LCD_Hotbar_6P_P0.8'), 'F', (10.2, 5.75, 0), '段码屏 FPC 热压焊盘；引脚顺序待屏厂定义')

# IMU
add('U3', 'LSM6DSV16X', IMU_PINS, ('Package_LGA', 'LGA-14_3x2.5mm_P0.5mm_LayoutBorder3x4y'), 'F', (19.5, 5.75, 0),
    '六轴 IMU；引脚已对 DS13510 Rev2 表2；2、3 接地（不用 Qvar），10、11 悬空')
add('C4', '100nF', two('V1V8', 'GND'), ('Capacitor_SMD', 'C_0402_1005Metric'), 'F', (19.5, 3.4, 0), 'IMU VDD')
add('C5', '100nF', two('V1V8', 'GND'), ('Capacitor_SMD', 'C_0402_1005Metric'), 'F', (20.5, 8.2, 0), 'IMU VDDIO')

# Flash
add('U4', 'MX25R6435F / GD25WQ128H', FLASH_PINS, ('Package_SON', 'WSON-8-1EP_4x4mm_P0.8mm_EP2.6x3mm'), 'F',
    (14.2, 5.0, 0), 'SPI Flash 二选一同焊盘；散热焊盘尺寸待两家规格书核对')
add('C6', '100nF', two('V1V8', 'GND'), ('Capacitor_SMD', 'C_0402_1005Metric'), 'F', (17.4, 2.2, 0), 'Flash VCC')
add('R1', '10k', two('FLASH_WP', 'V1V8'), ('Resistor_SMD', 'R_0402_1005Metric'), 'F', (12.9, 2.2, 0), 'WP# 上拉')
add('R2', '10k', two('FLASH_HOLD', 'V1V8'), ('Resistor_SMD', 'R_0402_1005Metric'), 'F', (15.2, 2.2, 0), 'HOLD# 上拉')

# I2C pull-ups
add('R3', '4.7k', two('I2C_SCL', 'V1V8'), ('Resistor_SMD', 'R_0402_1005Metric'), 'F', (22.3, 8.6, 90), 'I2C 上拉（阻值待核）')
add('R4', '4.7k', two('I2C_SDA', 'V1V8'), ('Resistor_SMD', 'R_0402_1005Metric'), 'F', (23.3, 8.6, 90), 'I2C 上拉（阻值待核）')

# PMIC
add('U2', 'nPM1300-QEAA', NPM_PINS, ('Package_DFN_QFN', 'QFN-32-1EP_5x5mm_P0.5mm_EP3.45x3.45mm'), 'F',
    (27.5, 5.75, 0), '引脚号是占位，必须按 nPM1300 规格书改；EP 尺寸待核')
add('L2', '2.2uH', two('BUCK1_SW', 'V1V8'), ('Inductor_SMD', 'L_Murata_DFE201610P'), 'F', (32.2, 1.6, 0), 'BUCK1 电感（值待核）')
add('L3', '2.2uH', two('BUCK2_SW', 'V3V0'), ('Inductor_SMD', 'L_Murata_DFE201610P'), 'F', (32.2, 9.9, 0), 'BUCK2 电感（值待核）')
add('C7', '10uF', two('V1V8', 'GND'), ('Capacitor_SMD', 'C_0402_1005Metric'), 'F', (25.6, 1.5, 0), 'BUCK1 输出（值待核）')
add('C8', '10uF', two('V3V0', 'GND'), ('Capacitor_SMD', 'C_0402_1005Metric'), 'F', (25.6, 10.0, 0), 'BUCK2 输出（值待核）')
add('C9', '10uF', two('VSYS', 'GND'), ('Capacitor_SMD', 'C_0402_1005Metric'), 'F', (27.6, 1.5, 0), 'VSYS/PVDD（值待核）')
add('C10', '4.7uF', two('VBAT', 'GND'), ('Capacitor_SMD', 'C_0402_1005Metric'), 'F', (27.6, 10.0, 0), 'VBAT（值待核）')
add('C11', '1uF', two('VBUS', 'GND'), ('Capacitor_SMD', 'C_0402_1005Metric'), 'F', (35.6, 7.9, 90), 'VBUS（值待核）')
add('C13', '1uF', two('VBUSOUT', 'GND'), ('Capacitor_SMD', 'C_0201_0603Metric'), 'F', (27.05, 1.9, 90), 'VBUSOUT 去耦（Nordic 设计指南：1µF）')
add('R5', 'TBD', two('VSET1', 'GND'), ('Resistor_SMD', 'R_0402_1005Metric'), 'F', (29.6, 1.5, 0), 'VSET1：选 BUCK1=1.8V 的阻值，查规格书')
add('R6', 'TBD', two('VSET2', 'GND'), ('Resistor_SMD', 'R_0402_1005Metric'), 'F', (29.6, 10.0, 0), 'VSET2：选 BUCK2=3.0V 的阻值，查规格书')
add('TH1', '10k NTC', two('NTC', 'GND'), ('Resistor_SMD', 'R_0402_1005Metric'), 'F', (23.3, 10.6, 0), '充电测温，靠近电池')

# VBUS input
add('D2', 'ESD/TVS', two('VBUS_IN', 'GND'), ('Diode_SMD', 'D_SOD-523'), 'F', (37.0, 9.8, 90), 'VBUS 防静电/浪涌')
# Polarity-free charging: self-driven MOSFET bridge, contacts CHG_A / CHG_B -> VBUS_IN / GND
# complementary N+P pair in SOT-563, pinout per DMC2400UV-class parts (placeholder, check the chosen part)
def bridge(drain, gate):
    return [(1, 'S_N', 'GND'), (2, 'G_N', gate), (3, 'D_P', drain),
            (4, 'S_P', 'VBUS_IN'), (5, 'G_P', gate), (6, 'D_N', drain)]
add('Q3', 'N+P MOS pair', bridge('CHG_A', 'CHG_B'), ('Package_TO_SOT_SMD', 'SOT-563'), 'F', (21.6, -2.0, 0),
    '充电整流桥 A 臂；引脚按 DMC2400UV 类占位，选型后核对')
add('Q4', 'N+P MOS pair', bridge('CHG_B', 'CHG_A'), ('Package_TO_SOT_SMD', 'SOT-563'), 'F', (24.6, -2.0, 0),
    '充电整流桥 B 臂；引脚按 DMC2400UV 类占位，选型后核对')
add('R7', '100k', two('VBUS_IN', 'GND'), ('Resistor_SMD', 'R_0402_1005Metric'), 'F', (34.5, 7.9, 90), '触点悬空时拉到 0V（防电解腐蚀）')
add('R8', '0R', two('VBUS_IN', 'VBUS'), ('Resistor_SMD', 'R_0402_1005Metric'), 'F', (33.4, 7.9, 90), '0R；正负由充电整流桥 Q3/Q4 处理')

# Charge indicator (nPM1300 LEDx is a 5mA current sink, no series resistor)
add('D3', 'LED 0402', [(1, 'K', 'CHG_LED'), (2, 'A', 'VSYS')], ('LED_SMD', 'LED_0402_1005Metric'), 'F', (9.0, 9.25, 90),
    '充电指示灯，LED0 配成充电指示；阳极接 VSYS 待核 nPM1300 规格书；镜片黑框留 Ø0.8 透光点')

# Battery + protection
add('R9', '0R', two('BAT+', 'VBAT'), ('Resistor_SMD', 'R_0402_1005Metric'), 'F', (31.6, 5.75, 90), '电流测量断点：拆掉接 PPK2')
add('U5', 'S-82M1A', PROT_PINS, ('swim', 'ABLIC_SNT-6A'), 'F', (34.8, 1.4, 0), '电池保护；VINI 接法和阈值版本待核 ABLIC 规格书')
add('Q2', 'Dual NMOS (CD)', DMOS_PINS, ('Package_TO_SOT_SMD', 'SOT-23-6'), 'F', (34.6, 4.8, 90),
    '共漏双 N-MOS；封装和引脚是占位，按选定型号改')
add('R10', '330R', two('VBAT', 'PROT_VDD'), ('Resistor_SMD', 'R_0402_1005Metric'), 'F', (37.0, 1.4, 90), '保护 IC 供电 RC（值待核）')
add('C12', '100nF', two('PROT_VDD', 'BAT-'), ('Capacitor_SMD', 'C_0402_1005Metric'), 'F', (37.0, 3.4, 90), '保护 IC 供电 RC')
add('R11', '2k', two('PROT_VM', 'GND'), ('Resistor_SMD', 'R_0402_1005Metric'), 'F', (37.0, 5.4, 90), 'VM 电阻（值待核）')
add('R12', 'TBD', two('PROT_VINI', 'GND'), ('Resistor_SMD', 'R_0402_1005Metric'), 'F', (37.0, 7.4, 90), 'VINI 接法待核')
add('J3', 'BATTERY', [(1, 'B+', 'BAT+'), (2, 'B-', 'BAT-')], ('swim', 'Battery_Tab_Pads'), 'B', (31.5, 5.75, 0),
    '电池极耳焊盘（底层）；位置按电池厂极耳图调整')

# Motor
add('Q1', 'PMZ290UNE2YL', [(1, 'G', 'MOTOR_G'), (2, 'S', 'GND'), (3, 'D', 'MOTOR-')], ('Package_TO_SOT_SMD', 'SOT-23'), 'F',
    (30.0, 10.0, 0), '马达开关；NXP PMZ290UNE2YL（SOT-883，1G 2S 3D）')
add('R13', '100R', two('MOTOR_EN', 'MOTOR_G'), ('Resistor_SMD', 'R_0402_1005Metric'), 'F', (17.9, 9.2, 0), '栅极串阻')
add('R14', '100k', two('MOTOR_G', 'GND'), ('Resistor_SMD', 'R_0402_1005Metric'), 'F', (17.9, 10.4, 0), '栅极下拉')
add('D1', 'RB521S30T1G', [(1, 'K', 'VSYS'), (2, 'A', 'MOTOR-')], ('Diode_SMD', 'D_SOD-323'), 'F', (20.5, 10.2, 0),
    '马达续流；RB521S30T1G（SOD-523，30V 200mA）')
add('M1', 'LCM04084521-B1', [(1, '+', 'VSYS'), (2, '-', 'MOTOR-')], ('swim', 'Motor_4x8_SMD_Placeholder'), 'B',
    (36.0, 5.75, 90), '马达贴片支架款，横放；焊盘为占位，按立创 C2992359 封装图改')

# Side FPC (buttons + charging contacts)
add('J2', 'SIDE_FPC', [(1, 'BTN1', 'BTN1_SHPHLD'), (2, 'BTN2', 'BTN2'), (3, 'GND', 'GND'),
                       (4, 'CHG_A', 'CHG_A'), (5, 'CHG_B', 'CHG_B')],
    ('swim', 'FPC_Pads_5P_P1.0'), 'F', (35.6, 5.75, 90), 'L 形 FPC：侧壁按键 + 底壳充电触点')

# Test points (bottom, under battery)
TPS = ['SWDIO', 'SWDCLK', 'NRESET', 'V1V8', 'GND', 'GND', 'VBAT', 'VBUS_IN', 'UART_TX', 'UART_RX', 'V3V0']
for i, net in enumerate(TPS):
    x = 9.0 + (i % 6) * 2.1
    y = 4.6 if i < 6 else 6.9
    add(f'TP{i + 1}', net, [(1, '1', net)], ('TestPoint', 'TestPoint_Pad_D1.0mm'), 'B', (x, y, 0), '产测/烧录测试点')

# ---- placement (board frame, mm) ----
POS = {'U1': (4.2, 5.75, 90), 'C1': (10.1, 2.3, 0), 'L1': (10.1, 0.95, 0), 'Y1': (10.85, 9.25, 0),
       'C2': (9.2, 10.75, 0), 'C3': (11.6, 10.75, 0), 'J1': (9.4, 5.5, 0),
       'U4': (14.5, 5.4, 0), 'R1': (12.9, 2.2, 0), 'R2': (15.2, 2.2, 0), 'C6': (17.4, 2.2, 0),
       'U3': (19.5, 5.75, 0), 'C4': (19.5, 3.4, 0), 'C5': (20.5, 8.2, 0), 'R3': (22.3, 8.4, 90), 'R4': (23.3, 8.4, 90),
       'U2': (27.7, 5.75, 0), 'C7': (25.6, 1.5, 0), 'C9': (27.6, 1.5, 0), 'R5': (29.6, 1.5, 0),
       'C8': (25.6, 10.0, 0), 'C10': (27.6, 10.0, 0), 'R6': (29.6, 10.0, 0), 'TH1': (23.6, 10.6, 0),
       'L2': (32.2, 1.6, 0), 'L3': (32.2, 9.9, 0), 'R9': (31.6, 5.75, 90),
       'U5': (34.8, 1.4, 0), 'Q2': (34.6, 4.8, 90), 'R10': (37.0, 2.75, 90), 'C12': (37.0, 4.65, 90),
       'R11': (37.0, 6.55, 90), 'R12': (37.0, 8.45, 90), 'D2': (23.2, 1.3, 0),
       'R8': (33.4, 7.9, 90), 'R7': (34.5, 7.9, 90), 'C11': (35.6, 7.9, 90),
       'Q1': (15.0, 9.75, 0), 'R13': (17.9, 9.2, 0), 'R14': (17.9, 10.4, 0), 'D1': (20.8, 10.4, 0),
       'J2': (19.0, 0.9, 0), 'J3': (31.5, 5.75, 0), 'M1': (35.6, 5.75, 90)}
for c in C:
    if c['ref'] in POS:
        c['pos'] = POS[c['ref']]

# ---- v0.3: 33mm board for battery 501025 (2026-10-22) ----
BOARD_W = 33.0
LCD_X = (9.4, 31.6)        # 22mm screen module (option A, shell v1.1 limit); option B = 27mm partly over the module
BAT_X = (3.0, 28.0)        # 501025 under the board, after the antenna keep-out
R0201 = ('Resistor_SMD', 'R_0201_0603Metric'); C0201 = ('Capacitor_SMD', 'C_0201_0603Metric')
FP = {'Q1': ('Package_TO_SOT_SMD', 'SOT-883'), 'Q2': ('Package_DFN_QFN', 'DFN-6-1EP_2x2mm_P0.65mm_EP1x1.6mm'),
      'D1': ('Diode_SMD', 'D_SOD-523'), 'D2': ('Diode_SMD', 'D_SOD-882')}
for r in ['R1', 'R2', 'R3', 'R4', 'R5', 'R6', 'R7', 'R8', 'R10', 'R11', 'R12', 'R13', 'R14', 'TH1']:
    FP[r] = R0201
for r in ['C2', 'C3', 'C4', 'C5', 'C6', 'C11', 'C12']:
    FP[r] = C0201
POS = {'R1': (12.4, 2.6, 0), 'R2': (13.9, 2.6, 0), 'C6': (15.4, 2.6, 0),
       'U4': (14.3, 5.6, 0), 'Q1': (13.8, 9.6, 0), 'R13': (15.4, 9.3, 0), 'R14': (15.4, 10.1, 0),
       'D1': (17.5, 10.3, 0), 'J2': (17.5, 0.9, 0), 'D2': (21.4, 1.3, 0),
       'U3': (18.9, 5.6, 0), 'C4': (18.9, 3.3, 0), 'C5': (19.6, 7.8, 0),
       'R3': (19.9, 9.9, 90), 'R4': (20.8, 9.9, 90), 'TH1': (22.3, 10.3, 0),
       'U2': (24.4, 5.75, 0), 'C7': (24.0, 1.5, 0), 'C9': (26.0, 1.5, 0), 'C8': (24.0, 10.3, 0), 'C10': (26.0, 10.3, 0),
       'L2': (29.0, 1.6, 0), 'L3': (29.0, 9.9, 0), 'R5': (31.8, 2.3, 90), 'R6': (31.8, 9.5, 90),
       'Q2': (29.3, 4.3, 90), 'U5': (31.6, 6.0, 90), 'C12': (31.2, 3.9, 90), 'R10': (32.0, 3.9, 90),
       'R11': (31.7, 7.7, 0), 'R12': (31.7, 8.45, 0), 'R9': (28.02, 7.2, 90),
       'R7': (29.3, 6.4, 0), 'R8': (29.3, 7.2, 0), 'C11': (29.3, 8.0, 0),
       'M1': (30.48, 5.75, 90), 'J3': (26.8, 5.75, 0)}
for c in C:
    if c['ref'] in FP:
        c['fp'] = FP[c['ref']]
    if c['ref'] in POS:
        c['pos'] = POS[c['ref']]

# ---- v0.4: board 33 x 12.5, R2 (shell v1.3 widened body, 2026-10-22) ----
BOARD_H = 12.5
CORNER_R = 2.0
DY = 0.5                    # everything moves +0.5 so it stays centred on the wider board
for c in C:
    x, y, r = c['pos']
    c['pos'] = (x, y + DY, r)
FP['M1'] = ('swim', 'Motor_LCM0408_Spring')
POS4 = {'D2': (21.0, 1.6, 0), 'Q3': (23.1, 1.6, 90), 'C7': (24.8, 1.9, 90), 'C9': (25.9, 1.9, 90),
        'TH1': (21.6, 10.8, 90), 'Q4': (23.3, 10.9, 90), 'C8': (25.0, 10.8, 90), 'C10': (26.1, 10.8, 90),
        'M1': (30.45, 4.75, 0), 'J3': (26.6, 6.25, 0)}
for c in C:
    if c['ref'] in FP:
        c['fp'] = FP[c['ref']]
    if c['ref'] in POS4:
        c['pos'] = POS4[c['ref']]

# ---- v0.5: motor in a case-floor pocket, spring contacts press on gold pads (Ryan 2026-10-22) ----
for c in C:
    if c['ref'] == 'M1':
        c['fp'] = ('swim', 'Motor_Contact_Pads')
        c['note'] = '马达放外壳底部凹槽，弹片顶在这两块镀金触点上，不焊；触点位置按规格书第 8 页（仅供参考），打样前用实物核'
    if c['ref'] == 'R5':
        c['pos'] = (30.95, 2.6, 0)
    if c['ref'] == 'R6':
        c['pos'] = (30.85, 10.0, 90)
HOLD_DOWN = [(31.65, 2.0, 32.8, 3.5), (31.65, 9.4, 32.8, 10.5)]   # top-side press points for the cover ribs

# ---- v0.5.1: low-profile buck inductors under the screen (Ryan 2026-10-23: height limit 0.9) ----
for c in C:
    if c['ref'] in ('L2', 'L3'):
        c['value'] = '2.2uH 0.6mm'
        c['note'] = 'BUCK%s 电感：2016 封装、高 ≤0.6mm（如 TDK TFM201606ALC 或 Murata DFE201206 级别；感值和饱和电流按 nPM1300 规格书核）' % ('1' if c['ref'] == 'L2' else '2')

# ---- v0.5.2: nPM1300 PS v1.1 checked (2026-10-25) ----
for c in C:
    if c['ref'] == 'R5':
        c['value'] = '47k 1%'; c['note'] = 'VSET1：47k → BUCK1 开机 1.8V（PS v1.1 表 18）'
    if c['ref'] == 'R6':
        c['value'] = '150k 1%'; c['note'] = 'VSET2：150k → BUCK2 开机 3.0V（PS v1.1 表 19）'
    if c['ref'] == 'D3':
        c['note'] = '充电指示灯，LED0 配成充电指示；阳极接 VSYS（PS v1.1 第 6.5 节）；镜片黑框留 Ø0.8 透光点'
    if c['ref'] == 'TH1':
        c['note'] = '充电测温 NTC 10k B=3380（PS v1.1 表 12 支持的型号）'

# ---- v0.6 test board (Ryan 2026-10-25): Sharp LS012B7DD01 on a snap-off strip, logic rail 3.0V ----
# LS012B7DD01 spec LD-27108A: pins 1 SCLK, 2 SI, 3 SCS, 4 EXTCOMIN, 5 DISP, 6 VDD 3V, 7 NC, 8 VSS;
# input high >= VDD-0.1, so the whole logic rail (BUCK1, was 1.8V) now defaults to 3.0V.
for c in C:
    c['pins'] = [(n, nm, 'VIO' if net == 'V1V8' else net) for n, nm, net in c['pins']]
    if c['value'] == 'V1V8':
        c['value'] = 'VIO'
    if c['ref'] == 'R5':
        c['value'] = '150k 1%'
        c['note'] = 'VSET1：150k → BUCK1 开机 3.0V（测试板，Sharp 屏要 3V 逻辑）；换 47k 回到 1.8V，也可开机后用 I2C 改'
MODULE_NETS.update({'P2.03': 'LCD_SCS', 'P1.12': 'LCD_DISP', 'P1.13': 'LCD_EXTCOMIN'})
u1 = [c for c in C if c['ref'] == 'U1'][0]
u1['pins'] = [(n, nm, MODULE_NETS.get(nm, net) if nm in ('P2.03', 'P1.12', 'P1.13') else net) for n, nm, net in u1['pins']]

STRIP_X = (35.0, 45.0)      # snap-off test strip, joined to the board by a 4mm bridge with mouse bites
BRIDGE_Y = (4.25, 8.25)
MOUSE_BITES = [(33.4, y) for y in (4.65, 5.45, 7.05, 7.85)]   # NPTH 0.5mm on the strip side of x=33

add('J4', 'LS012B7DD01 FPC 8P 0.5', [(1, 'SCLK', 'J4_SCLK'), (2, 'SI', 'J4_SI'), (3, 'SCS', 'J4_SCS'),
                                      (4, 'EXTCOMIN', 'J4_EXTCOMIN'), (5, 'DISP', 'J4_DISP'), (6, 'VDD', 'VIO'),
                                      (7, 'NC', None), (8, 'VSS', 'GND'), ('MP', 'MP', 'GND')],
    ('Connector_FFC-FPC', 'Hirose_FH12-8S-0.5SH_1x08-1MP_P0.50mm_Horizontal'), 'F', (39.9, 6.25, 90),
    'Sharp 屏插座（测试条上）；封装用 FH12 占位。屏 FPC 厚 0.2mm，原厂配 FCI 59453-08111F，买座子要选 0.2mm FPC 款，并核对触点朝向')
add('C14', '2.2uF', two('VIO', 'GND'), ('Capacitor_SMD', 'C_0402_1005Metric'), 'B', (43.0, 6.25, 90), 'Sharp 屏 VDD 去耦（规格书推荐 2.2µF）')
for i, (src, dst, y) in enumerate([('FLASH_SCK', 'J4_SCLK', 1.6), ('FLASH_SI', 'J4_SI', 2.6), ('LCD_SCS', 'J4_SCS', 3.6),
                                   ('LCD_EXTCOMIN', 'J4_EXTCOMIN', 8.9), ('LCD_DISP', 'J4_DISP', 9.9)]):
    add('R%d' % (15 + i), '0R', two(src, dst), ('Resistor_SMD', 'R_0201_0603Metric'), 'F', (35.9, y, 0),
        'Sharp 屏信号串联 0R，拆掉可隔离（SCLK/SI 和 Flash 共用）')
# segment LCD hot-bar pads J1 stay on the main board (same as v0.5) so the custom LCD still fits after the strip is snapped off

# ---- v0.6.1: one side button only (Ryan 2026-10-25): BTN2 removed, J2 pin 2 left NC so the FPC layout stays ----
for c in C:
    if c['ref'] == 'U1':
        c['pins'] = [(n, nm, None if net == 'BTN2' else net) for n, nm, net in c['pins']]
    if c['ref'] == 'J2':
        c['pins'] = [(n, nm, None) if nm == 'BTN2' else (n, nm, net) for n, nm, net in c['pins']]
        c['note'] = 'L 形 FPC：侧壁按键（只留 1 颗，接 SHPHLD）+ 底壳充电触点；第 2 脚空（原 BTN2）'

# ---- doc fix: U2 pins were verified in v0.5.2 ----
for c in C:
    if c['ref'] == 'U2':
        c['note'] = '引脚已对 nPM1300 PS v1.1 表 35；EP 尺寸待核封装图'

# ---- v0.6.2 (2026-10-28): datasheet check (pcb/规格书核对_B类.md + nPM1300 PS v1.1 tables 18/19) ----
# VSET1 only reaches 2.7V by resistor (table 18; 150k = 2.5V, the 3.0V row is VSET2). VIO now starts at 2.7V
# (Sharp VDD min 2.7, input high >= VDD-0.1 is met because the IOs share the rail); firmware may raise it over I2C.
C0603 = ('Capacitor_SMD', 'C_0603_1608Metric')
for c in C:
    if c['ref'] == 'R5':
        c['value'] = '300k 1%'
        c['note'] = 'VSET1：250–500k → BUCK1 开机 2.7V（PS v1.1 表 18 上限；150k 只有 2.5V）。换 47k 回到 1.8V；开机后可用 I2C 调到 2.8–3.0V'
    if c['ref'] in ('C7', 'C8', 'C9'):
        c['fp'] = C0603
        c['note'] = {'C7': 'BUCK1 输出', 'C8': 'BUCK2 输出', 'C9': 'VSYS/PVDD'}[c['ref']] + ' 10µF 0603（Nordic 参考用 0603；0402 直流偏压降额太大）；高 ≤0.9'
    if c['ref'] in ('C2', 'C3'):
        c['note'] = '晶振负载电容，默认不贴：用 nRF 内部电容，晶振选 CL≤9pF（2012 封装）'
    if c['ref'] == 'Y1':
        c['note'] = '32.768kHz 2012，CL≤9pF（nRF54L15 LFXO 内部负载电容上限 9pF；不要 12.5pF 款）'
    if c['ref'] == 'L1':
        c['note'] = 'nRF DC/DC 电感 4.7µH，接 DCC(28)–DECD(30)，与 Raytac 规格书第 34 页参考电路一致；DECD 电容模组内置'
POS62 = {'Q3': (23.0, 1.6, 90), 'C7': (24.83, 1.58, 90), 'C9': (26.30, 1.58, 90), 'C13': (27.4, 1.9, 90),
         'C8': (25.15, 10.92, 90), 'C10': (26.4, 10.8, 90)}
for c in C:
    if c['ref'] in POS62:
        c['pos'] = POS62[c['ref']]
for c in C:
    if c['ref'] == 'U2':
        c['note'] = '引脚已对 nPM1300 PS v1.1 表 35；散热焊盘 3.45 在封装图 3.4–3.6 范围内'

# ---- v0.6.3 (2026-10-28): nPM1300 Fig 54 (PS v1.1 p157) caps + PMIC re-placement ----
# VSYS(20)+PVDD(4) get 3 x 10uF like the reference (C9 + C15 to PVSS1, C16 to PVSS2); VDDIO(12) gets 100nF.
# U2 turned 180 deg so SW1/PVDD/SW2 (pins 3-5) face the inductors instead of the IMU.
add('C15', '10uF', two('VSYS', 'GND'), C0603, 'F', (0, 0, 0), 'PVDD 10µF 0603，地端贴 PVSS1（2 脚）；图 54 的 C2')
add('C16', '10uF', two('VSYS', 'GND'), C0603, 'F', (0, 0, 0), 'PVDD 10µF 0603，地端贴 PVSS2（6 脚）；图 54 的 C3')
add('C17', '100nF', two('VIO', 'GND'), ('Capacitor_SMD', 'C_0201_0603Metric'), 'F', (0, 0, 0), 'nPM1300 VDDIO（12 脚）去耦；图 54 的 C13')
for c in C:
    if c['ref'] == 'C9':
        c['note'] = 'VSYS 10µF 0603（图 54 的 C4，VSYS/PVDD 共 3 颗）；高 ≤0.9'
    if c['ref'] in ('C11', 'C13'):
        c['fp'] = ('Capacitor_SMD', 'C_0402_1005Metric')
        c['note'] = {'C11': 'VBUS', 'C13': 'VBUSOUT'}[c['ref']] + ' 1µF 0402，耐压 ≥10V（0201 多为 6.3V，接 5V 余量不够）'
    if c['ref'] == 'C10':
        c['note'] = 'VBAT 4.7µF 0402，耐压 ≥10V（图 54 用 2.2µF，偏大无妨）'
for c in C:
    if c['ref'] == 'U2':
        c['pos'] = (24.4, 6.25, 180)
# placed with placer.py (courtyard-legal greedy search, cost = pad distance to the nPM1300 pins they serve)
POS63 = {'C15': (28.28, 7.005, 270), 'C16': (28.28, 4.03, 90), 'L2': (28.6, 9.75, 270), 'L3': (30.275, 6, 0), 'C7': (26.055, 10.13, 180), 'C8': (30.38, 8.53, 270), 'C17': (24.975, 2.75, 0), 'C9': (25.58, 1.655, 0), 'C10': (20.785, 3.685, 90), 'C11': (20.785, 8.51, 270), 'C13': (19.41, 9.11, 180), 'R5': (19.975, 3.9, 90), 'R6': (19.625, 2.85, 180), 'R8': (21.2, 0.65, 180), 'R7': (24.8, 0.575, 0), 'R9': (25.33, 11.345, 180), 'Q2': (30.275, 3, 90), 'U5': (28.125, 1.35, 90), 'R10': (26.525, 0.575, 0), 'C12': (29.725, 0.6, 0), 'R11': (26.525, 2.75, 180), 'R12': (31.125, 1, 0)}
for c in C:
    if c['ref'] in POS63:
        c['pos'] = POS63[c['ref']]

# ---- v0.6.4 (Ryan 2026-10-29): I2C pull-ups 10k (Nordic Fig 54 uses 10k; 100kHz, lower current) ----
for c in C:
    if c['ref'] in ('R3', 'R4'):
        c['value'] = '10k'
        c['note'] = 'I2C 上拉 10k（Ryan 2026-10-29 定；和 nPM1300 参考图 54 一致，I2C 跑 100kHz）'
# Q3/Q4: Diodes DMC2400UV-7 (LCSC C177025). Pinout checked against DS35537 Rev.11 top view:
# 1 S1, 2 G1, 3 D2, 4 S2, 5 G2, 6 D1 with Q1 = N -> same as bridge() above, footprint unchanged.
# Gate rating N ±12V / P ±8V leaves margin over the 5V the bridge puts on the gates.
for c in C:
    if c['ref'] in ('Q3', 'Q4'):
        c['value'] = 'DMC2400UV-7'
        c['note'] = '充电整流桥 %s 臂：N+P 互补 MOS，SOT-563，LCSC C177025；引脚已按规格书 DS35537 核对（1 S_N、2 G_N、3 D_P、4 S_P、5 G_P、6 D_N）。备选 onsemi NTZD3155C（引脚相同，但栅压只有 ±6V）' % ('A' if c['ref'] == 'Q3' else 'B')

# ---- Flash fixed (Ryan 2026-10-29): Macronix MX25R6435FZAIL0, 8-USON 4x4 0.8mm, EP 3.0x2.3 nominal ----
# Pin 7 is RESET# on this ordering code (HOLD# on others); R2 pulls it up either way. EP left floating per datasheet note.
for c in C:
    if c['ref'] == 'U4':
        c['value'] = 'MX25R6435FZAIL0'
        c['pins'] = [(n, 'RESET#' if nm == 'HOLD#' else nm, net) for n, nm, net in c['pins']]
        c['note'] = 'SPI Flash 64Mbit，旺宏 MX25R6435FZAIL0（8-USON 4×4，0.8mm 间距，LCSC C2802847）；散热焊盘规格书 3.0×2.3，封装焊盘 3.0×2.6 可用，悬空不接；第 7 脚为 RESET#，R2 上拉'
    if c['ref'] == 'R2':
        c['note'] = 'Flash 第 7 脚 RESET# 上拉'

# ---- J4 (Ryan 2026-10-29): Amphenol FCI 59453-081110ECHLF, footprint drawn from drawing 59453 rev G ----
# Sharp FPC contacts are on the panel back (spec LD-27108A p27 detail A), so with this bottom-contact socket the
# panel faces up; FPC pin 1 lands on socket pin 1 (checked by flipping detail A), so the J4 pin map is unchanged.
for c in C:
    if c['ref'] == 'J4':
        c['value'] = '59453-081110ECHLF'
        c['fp'] = ('swim', 'Amphenol_59453-081110ECHLF')
        c['note'] = 'Sharp 屏插座（测试条上）：Amphenol FCI 59453-081110ECHLF，8P 0.5mm 下接触，配 0.2mm FPC，高 0.9mm；封装按图纸 59453 Rev G 第 5 页。屏的金手指在背面，插好后屏幕朝上。立创没货，Digikey/Mouser 采购、手焊'

# ---- v0.6.7 (2026-10-29): battery protection per ABLIC S-82M1A datasheet Rev.1.4 (Figure 12 / Table 11) ----
# Cell LP501025: 4.20V charge limit, 3.0V discharge end, 1C = 100mA max charge/discharge.
# S-82M1AAF: VCU 4.250 / VCL 4.100, VDL 2.50 / VDU 3.00, VDIOV 25mV, VSHORT 40mV, VCIOV -15mV, delay set (4)
# (tDIOV 64ms rides through motor start), 0V charge inhibited. R3 (our R12) = 100mOhm sense resistor between
# battery- and VINI/FET1 source: discharge OC 250mA, short 400mA, charge OC 150mA.
# Q2 = onsemi NTZD3154N dual N (SOT-563, pins 1 S1, 2 G1, 3 D2, 4 S2, 5 G2, 6 D1, Vth <= 1.0V < VDL).
for c in C:
    r = c['ref']
    if r == 'U5':
        c['value'] = 'S-82M1AAF-I6T1U7'
        c['note'] = '电池保护 ABLIC S-82M1AAF-I6T1U7（SNT-6A）：过充 4.25V/恢复 4.10V，过放 2.50V/恢复 3.00V，放电过流 25mV、短路 40mV、充电过流 -15mV（配 R12 100mΩ 即 250mA/400mA/150mA），禁止 0V 充电，工作电流 0.6µA；Mouser/ABLIC 代理采购。焊上电池后要插一次充电器才会开始放电'
    if r == 'Q2':
        c['value'] = 'NTZD3154NT1G'
        c['fp'] = ('Package_TO_SOT_SMD', 'SOT-563')
        c['pins'] = [(1, 'S1', 'PROT_VINI'), (2, 'G1', 'PROT_DO'), (3, 'D2', 'PROT_D'),
                     (4, 'S2', 'GND'), (5, 'G2', 'PROT_CO'), (6, 'D1', 'PROT_D')]
        c['note'] = '保护用双 N-MOS（共漏接法），onsemi NTZD3154NT1G，SOT-563，LCSC C145189；FET1（DO 控放电）源极接 VINI，FET2（CO 控充电）源极接 GND，两漏极相连；Vth ≤1.0V，2.5V 栅压时每颗约 0.5Ω'
    if r == 'R12':
        c['value'] = '100mΩ 1%'
        c['fp'] = ('Resistor_SMD', 'R_0402_1005Metric')
        c['pins'] = [(1, '1', 'BAT-'), (2, '2', 'PROT_VINI')]
        c['note'] = '过流检测电阻（规格书图 12 的 R3），电池负极 → VINI/Q2 源极；100mΩ 0402 1%，100mA 时压降 10mV'
    if r == 'R10':
        c['value'] = '330R'
        c['note'] = '保护 IC VDD 电阻（规格书 R1，330Ω 才保证过充检测精度）'
    if r == 'R11':
        c['value'] = '470R'
        c['note'] = 'VM 电阻（规格书 R2，300–750Ω，典型 470Ω；防充电器反接和 ESD）'
    if r == 'C12':
        c['note'] = '保护 IC VDD 电容（规格书 C1，0.1µF）'
POS67 = {'U5': (29.925, 3.6, 270), 'Q2': (29.675, 1.15, 180), 'R12': (31.755, 3.97, 0), 'C12': (31.875, 5.15, 270),
         'R10': (31.875, 6.55, 90), 'R11': (32.575, 5.15, 270)}   # placer.py, spec67b.json (SNT-6A land per ABLIC drawing is wider)
for c in C:
    if c['ref'] in POS67:
        c['pos'] = POS67[c['ref']]

# ---- v0.6.8 (Ryan 2026-10-29, casing thread s3): J4 -> top-contact 59453-082110ECHLF ----
# Test case stacks the Sharp panel face-up over the main board; the FPC makes a U-bend past the strip end, so its
# contacts face up at the socket (top contact) and the panel is flipped about the FPC axis: FPC pin m lands on
# socket pad 9-m. Footprint kept from the bottom-contact drawing (SFVL shares housing/tabs) -- verify against the
# top-contact drawing 59453-0_2110ECHLF when Ryan uploads it.
J4_FPC = {1: ('SCLK', 'J4_SCLK'), 2: ('SI', 'J4_SI'), 3: ('SCS', 'J4_SCS'), 4: ('EXTCOMIN', 'J4_EXTCOMIN'),
          5: ('DISP', 'J4_DISP'), 6: ('VDD', 'VIO'), 7: ('NC', None), 8: ('VSS', 'GND')}
for c in C:
    if c['ref'] == 'J4':
        c['value'] = '59453-082110ECHLF'
        c['pins'] = [(k, J4_FPC[9 - k][0], J4_FPC[9 - k][1]) for k in range(1, 9)] + [('MP', 'MP', 'GND')]
        c['note'] = ('Sharp 屏插座（测试条上）：Amphenol FCI 59453-082110ECHLF，8P 0.5mm 上接触，配 0.2mm FPC，高 0.88mm。'
                     '测试壳里屏正面朝上叠在主板上方，排线绕 U 形弯插入，脚序反过来：座子第 k 脚 = 屏 FPC 第 9−k 脚。'
                     '封装暂沿用下接触款图纸，待上接触款图纸 59453-0_2110ECHLF 核对。Digikey/Mouser 采购、手焊')

# ---- v0.6.9 (2026-10-29): C14 to the top so every soldered SMD part is on one side (hot-plate reflow) ----
# Beside J4 on the strip, clear of the FPC (centred on J4, 4.5 wide) and of the case edge rails (Y >= 11.45).
for c in C:
    if c['ref'] == 'C14':
        c['side'] = 'F'
        c['pos'] = (39.9, 10.4, 0)
        c['note'] = 'Sharp 屏 VDD 去耦（规格书推荐 2.2µF）；v0.6.9 挪到顶面 J4 旁边，整板贴片只在顶面，可用热台一次焊完'

# ---- v0.7.0 (Ryan 2026-10-29): test board drives a 0.95" AMOLED bare panel (SH8501A, 15P 0.3mm FPC, SPI);
# the Sharp panel moves to a breadboard. No snap-off strip: the board is extended to 38mm and J4 becomes a
# 15P 0.3mm back-flip FPC socket at the motor end, FPC opening facing -X (opening = odd-row / fitting side per
# the AFE03 and FH26W drawings: notch on the slot face, actuator at the rear) (case thread: panel FPC leaves the
# panel's +X short edge and comes back down into the socket). Footprint = Hirose FH26 pattern, which JUSHUO
# AFE03-S15xMA-1H shares (upper/lower contact variants, same land). Pin map waits for the panel FPC pinout.
STRIP_X = None
MOUSE_BITES = []
BOARD_L = 38.0
for c in C:
    if c['ref'] == 'J4':
        c['value'] = 'AFE03-S15FMA-1H'
        c['fp'] = ('Connector_FFC-FPC', 'Hirose_FH26-15S-0.3SHW_2Rows-15Pins-1MP_P0.60mm_Horizontal')
        c['pins'] = [(k, str(k), None) for k in range(1, 16)] + [('MP', 'MP', 'GND')]
        c['pos'] = (35.65, 6.25, 0)
        c['note'] = ('AMOLED 屏座 15P 0.3mm 后翻盖，高 1.0：JUSHUO AFE03-S15FMA-1H（下接触，LCSC C262541）；'
                     '若排线金手指朝上换 AFE03-S15EMA-1H（上接触，焊盘相同）。封装 = Hirose FH26 焊盘（与 AFE03 图纸一致）。'
                     'FPC 从 −X 侧插入：按 AFE03 和 Hirose FH26W 图纸，插入口在第 1 脚那排（0.8 长焊盘、带固定脚）一侧，后翻盖在另一侧。引脚定义待店家给出')
    if c['ref'] in ('R15', 'R16', 'R17'):
        c['pos'] = ({'R15': 33.9, 'R16': 34.9, 'R17': 35.9}[c['ref']], 1.5, 90)
        c['note'] = 'AMOLED 信号串联 0R（SCK/MOSI 和 Flash 共用，拆掉可隔离）'
    if c['ref'] in ('R18', 'R19'):
        c['pos'] = ({'R18': 33.9, 'R19': 34.9}[c['ref']], 11.0, 90)
        c['note'] = 'AMOLED 信号串联 0R：R18 = DC（原 EXTCOMIN），R19 = RST（原 DISP）'
    if c['ref'] == 'C14':
        c['pos'] = (36.3, 11.0, 90)
        c['note'] = '屏电源去耦 2.2µF（接哪一路等屏规格书）'

# ---- v0.8 (Ryan 2026-10-30): simplify for routing ----
# 1) Charging contacts fixed polarity (magnetic cable is keyed): rectifier bridge Q3/Q4 and the 0R R8 removed,
#    J2.4 = VBUS (+5V), J2.5 = GND. VBUS_IN merged into VBUS.
# 2) IMU on the shared I2C bus with the nPM1300 and the segment LCD: CS -> VIO (I2C mode), SDO/SA0 -> GND
#    (address 0x6A; nPM1300 is 0x6B). INT2 not used (all IMU interrupts routed to INT1 in firmware).
# 3) Module pins re-assigned to the right-hand column next to the parts they serve (P1.02/P1.03 = NFC pins left free):
#    P1.04 PMIC_IRQ, P1.05 MOTOR_EN (P1 keeps PWM20-22 available), P1.06 IMU_INT1, P1.07 I2C_SDA (next to the
#    P1.08 SCL clock pin), P2.07 LCD_RST, P2.09 LCD_DC. AMOLED reset shares LCD_RST with the segment LCD.
#    Kept: SPIM00 dedicated pins P2.01/P2.02/P2.04/P2.05 (flash SCK/SI/SO/CS), P2.03 LCD_SCS, P1.08 I2C_SCL,
#    P0.03/P0.04 UART, XL1/XL2, SWD.
# 4) Placement tweaks from the Fable routing thread (route_v0.7/tools/pre.py): crystal next to XL1/XL2, C16 flipped,
#    protection cluster re-stacked, TP6 off U3.
C[:] = [c for c in C if c['ref'] not in ('Q3', 'Q4', 'R8')]
NEWMAP = {'P2.01': 'FLASH_SCK', 'P2.02': 'FLASH_SI', 'P2.04': 'FLASH_SO', 'P2.05': 'FLASH_CS',
          'P2.03': 'LCD_SCS', 'P1.04': 'PMIC_IRQ', 'P1.05': 'MOTOR_EN', 'P1.06': 'IMU_INT1', 'P1.07': 'I2C_SDA',
          'P1.08': 'I2C_SCL', 'P2.07': 'LCD_RST', 'P2.09': 'LCD_DC', 'P0.03': 'UART_TX', 'P0.04': 'UART_RX',
          'P1.00/XL1': 'XL1', 'P1.01/XL2': 'XL2'}
RENAME = {'VBUS_IN': 'VBUS', 'LCD_EXTCOMIN': 'LCD_DC', 'J4_EXTCOMIN': 'J4_DC', 'LCD_DISP': 'LCD_RST', 'J4_DISP': 'J4_RST'}
for c in C:
    r = c['ref']
    if r == 'U1':
        c['pins'] = [(n, nm, NEWMAP.get(nm) if (nm.startswith('P') and not nm.startswith('PV')) else net) for n, nm, net in c['pins']]
        continue
    c['pins'] = [(n, nm, RENAME.get(net, net)) for n, nm, net in c['pins']]
    if r == 'U3':
        m = {1: 'GND', 9: None, 12: 'VIO', 13: 'I2C_SCL', 14: 'I2C_SDA'}
        c['pins'] = [(n, nm, m.get(n, net)) for n, nm, net in c['pins']]
        c['note'] = '六轴 IMU，I2C 接法（v0.8）：CS 接 VIO 选 I2C，SDO/SA0 接地 → 地址 0x6A（nPM1300 是 0x6B，不冲突）；只用 INT1，INT2 悬空；2、3 接地（不用 Qvar），10、11 悬空。引脚对 DS13510 Rev2 表 2'
    if r == 'J2':
        c['pins'] = [(n, nm, {4: 'VBUS', 5: 'GND'}.get(n, net)) for n, nm, net in c['pins']]
        c['note'] = 'L 形 FPC：侧壁按键（接 SHPHLD）+ 底壳充电触点；v0.8 起充电触点固定极性：第 4 脚 +5V，第 5 脚 GND（磁吸线防反插）；第 2 脚空'
    if r == 'R7':
        c['note'] = '充电触点悬空时把 VBUS 拉到 0V（防电解腐蚀）'
    if r == 'D2':
        c['note'] = 'VBUS 防静电/浪涌（单向 5V TVS，反接时正向导通钳位）'
    if r == 'R18':
        c['note'] = 'AMOLED D/C 串联 0R'
    if r == 'R19':
        c['note'] = 'AMOLED 复位串联 0R（和段码屏共用 LCD_RST，一块板只装一种屏）'
    if r in ('R15', 'R16', 'R17'):
        c['note'] = 'AMOLED 信号串联 0R（SCK/MOSI 和 Flash 共用，拆掉可隔离）'
    if r == 'R13':
        c['note'] = '栅极串阻；MOTOR_EN 在 P1.05（v0.8），可用 PWM20–22 调强度'
POS8 = {'Y1': (6.6, 1.5, 0), 'C2': (4.9, 0.9, 90), 'C3': (8.25, 0.9, 90), 'C16': (28.28, 3.87, -90),
        'R11': (31.9, 4.2, 0), 'R12': (32.66, 5.6, 90), 'C12': (32.66, 7.3, 90), 'R10': (32.6, 8.7, 90),
        'TP6': (19.35, 6.3, 0)}
for c in C:
    if c['ref'] in POS8:
        x, y, r = POS8[c['ref']]
        c['pos'] = (x, y - 0.0, r)
# 5) (Ryan 2026-10-30) battery = 501025 with its own protection board (PCM): U5, Q2, R10, R11, R12, C12 removed,
#    J3.2 (cell -) goes straight to GND. The PCM adds ~2-4mm at the tab end; the test case is larger and takes it.
C[:] = [c for c in C if c['ref'] not in ('U5', 'Q2', 'R10', 'R11', 'R12', 'C12')]
for c in C:
    if c['ref'] == 'J3':
        c['pins'] = [(n, nm, 'GND' if net == 'BAT-' else net) for n, nm, net in c['pins']]
        c['note'] = '电池引线焊盘（底层）：B+ / B−，接 501025 带保护板电芯的输出线（v0.8 起保护电路在电池上）'

# ---- v0.8.1 (Ryan 2026-10-30, screen thread): test panel = 0.96" IPS TFT Wisevision N096-1608TBBIG11-H13
# (LCSC C2890616, ST7735S, 4-wire SPI, 80x160), datasheet pcb/ref/Wisevision_N096-1608TBBIG11-H13_C2890616.pdf.
# Its 13P 0.7mm FPC tail is a solder type (plated finger holes): J4 becomes 13 solder pads on F.Cu on the +X
# extension; the FPC leaves the panel's short edge, drops onto the extension and runs +X (case thread option B).
# Pin 1 at -Y (front view: pin 1 on the right with the tail pointing away; a fold about Y would not change that).
# VDD (2.5-3.3V) and logic run from VIO (BUCK1, 2.7V at boot). Backlight: 1 white LED, Vf 2.9-3.1V, If 15-20mA:
# LEDA from VBAT through R20 68R (4.2V -> <=19mA), LEDK switched low-side by Q5 (same NMOS as the motor),
# gate = LCD_BL on P1.13 (PWM20-22 for dimming) with R21 100k pull-down. 0R R15-R19 and C14 move clear of the tail.
TFT_PINS = {1: ('NC', None), 2: ('NC', None), 3: ('SDA', 'J4_SI'), 4: ('SCL', 'J4_SCLK'), 5: ('RS', 'J4_DC'),
            6: ('RESET', 'J4_RST'), 7: ('CS', 'J4_SCS'), 8: ('GND', 'GND'), 9: ('NC', None), 10: ('VDD', 'VIO'),
            11: ('LEDK', 'BL_K'), 12: ('LEDA', 'BL_A'), 13: ('GND', 'GND')}
for c in C:
    r = c['ref']
    if r == 'J4':
        c['value'] = 'N096-1608TBBIG11-H13'
        c['fp'] = ('swim', 'TFT_FPC_Solder_13P_P0.7')
        c['pins'] = [(k, TFT_PINS[k][0], TFT_PINS[k][1]) for k in range(1, 14)]
        c['pos'] = (36.0, 6.25, 0)
        c['note'] = ('0.96 寸 IPS TFT（Wisevision N096-1608TBBIG11-H13，LCSC C2890616，ST7735S）排线焊盘：13P 0.7mm，'
                     '焊盘 0.4×2.4；排线从屏短边出来，往下贴到延长段顶面，尾部朝 +X，金手指朝下焊；第 1 脚在 −Y 侧（按规格书正视图推断，焊前对实物核对）')
        c['lcsc'] = 'C2890616'
    if r == 'U1':
        c['pins'] = [(n, nm, 'LCD_BL' if nm == 'P1.13' else net) for n, nm, net in c['pins']]
    if r in ('R15', 'R16', 'R17', 'R18', 'R19'):
        c['pos'] = {'R16': (33.75, 3.45, 0), 'R15': (32.35, 4.25, 0), 'R18': (33.75, 4.85, 0),
                    'R19': (32.35, 5.55, 0), 'R17': (33.75, 6.25, 0)}[r]
        c['note'] = {'R15': 'TFT SCL 串联 0R（和 Flash SCK 共用，拆掉可隔离）', 'R16': 'TFT SDA 串联 0R（和 Flash SI 共用）',
                     'R17': 'TFT CS 串联 0R', 'R18': 'TFT RS(D/C) 串联 0R', 'R19': 'TFT 复位串联 0R（和段码屏共用 LCD_RST）'}[r]
    if r == 'C14':
        c['pos'] = (34.0, 7.75, 90)
        c['note'] = 'TFT VDD 去耦'
add('Q5', 'PMZ290UNE2YL', [(1, 'G', 'LCD_BL'), (2, 'S', 'GND'), (3, 'D', 'BL_K')], ('Package_TO_SOT_SMD', 'SOT-883'), 'F',
    (32.4, 8.3, 0), 'TFT 背光低边开关（和马达同型号）', 'C478155')
add('R20', '68', two('VBAT', 'BL_A'), ('Resistor_SMD', 'R_0201_0603Metric'), 'F', (33.75, 10.0, 0),
    'TFT 背光限流 0201（20mA 时约 27mW）：VBAT 4.2V 时约 17–19mA，3.7V 时约 10mA')
add('R21', '100k', two('LCD_BL', 'GND'), ('Resistor_SMD', 'R_0201_0603Metric'), 'F', (32.35, 6.9, 0),
    '背光栅极下拉（开机时背光关）')
# ---- v0.8.1 BOM pass (2026-10-30): values follow the parts found on LCSC ----
# R5 300k -> 470k (any 250-500k gives VOUT1 = 2.7V, PS v1.1 table 18); R20 68R -> 75R (Vf 2.9V @ 4.2V -> 17mA);
# L2/L3 = Murata DFE201610P-2R2M (1.0mm high, test board only; production needs <=0.65mm, e.g. DFE2016CKA-2R2M).
for c in C:
    r = c['ref']
    if r == 'R5':
        c['value'] = '470k 1%'
        c['note'] = 'VSET1：470k（250–500k 都是开机 2.7V，PS v1.1 表 18）。换 47k 回到 1.8V；开机后可用 I2C 调到 2.8–3.0V'
    if r == 'R20':
        c['value'] = '75'
        c['note'] = 'TFT 背光限流 0201：VBAT 4.2V 时约 15–17mA，3.7V 时约 9mA'
    if r in ('L2', 'L3'):
        c['value'] = '2.2uH'
        c['note'] = ('BUCK%s 电感 2.2µH：测试板用 Murata DFE201610P-2R2M（高 1.0mm，立创 C237554）；'
                     '正式版屏下限高 0.9，要换 ≤0.65mm 的（如 DFE2016CKA-2R2M）') % ('1' if r == 'L2' else '2')
    if r == 'L1':
        c['note'] += '；选 TDK MLZ1608M4R7WT000（立创 C76799）'
    if r == 'Y1':
        c['note'] += '；选 Seiko SC-20S 9pF（立创 C97603）'
    if r == 'D2':
        c['value'] = 'PESD5V0S1BL'

# ---- v0.8.2 (Ryan 2026-10-31, test-build thread) ----
# 1) Reverse-polarity protection on the charging input: the v0.8 fixed-polarity contacts only had the ESD diode,
#    so a wrongly wired cable would put -5V on nPM1300 VBUS. D4 Schottky (Nexperia PMEG3002AEL, SOD-882, 40V 200mA,
#    Vf ~0.4V at 50mA; LCSC C478015) in series: J2.4 (contact +) -> VBUS_IN -> D4 -> VBUS. D2 (ESD) and R7 (bleeder)
#    stay on the contact side (VBUS_IN) so the contact is still pulled to 0V when idle.
#    nPM1300 VBUS needs >= 4.0V to charge; 5V - 0.45V leaves margin.
# 2) LCD_SCS pull-up R23 100k to VIO: the TFT shares SCK/SI with the flash, so a floating TFT CS during reset/boot
#    could let it latch flash traffic. A FLASH_CS pull-up (R22) did not fit next to U4/U1 without moving parts;
#    with SCK idle the flash cannot see a command, and firmware drives FLASH_CS high at start-up.
for c in C:
    r = c['ref']
    if r in ('D2', 'R7'):
        c['pins'] = [(n, nm, 'VBUS_IN' if net == 'VBUS' else net) for n, nm, net in c['pins']]
    if r == 'J2':
        c['pins'] = [(n, nm, 'VBUS_IN' if net == 'VBUS' else net) for n, nm, net in c['pins']]
        c['note'] = ('L 形 FPC：侧壁按键（接 SHPHLD）+ 底壳充电触点；充电触点固定极性：第 4 脚 +5V（VBUS_IN，经 D4 防反接到 VBUS），'
                     '第 5 脚 GND；第 2 脚空')
    if r == 'D2':
        c['note'] = 'VBUS_IN 防静电/浪涌（触点侧）'
    if r == 'R7':
        c['note'] = '充电触点悬空时把 VBUS_IN 拉到 0V（防电解腐蚀）'
    if r == 'TP8':
        c['value'] = 'VBUS'
add('D4', 'PMEG3002AEL', [(1, 'K', 'VBUS'), (2, 'A', 'VBUS_IN')], ('Diode_SMD', 'D_SOD-882'), 'F', (16.9, 2.7, 180),
    '充电输入防反接肖特基（v0.8.2）：40V 200mA，50mA 时压降约 0.4V；SOD-882 第 1 脚 = 阴极', 'C478015')
add('R23', '100k', two('LCD_SCS', 'VIO'), ('Resistor_SMD', 'R_0201_0603Metric'), 'F', (31.9, 1.1, 0),
    'TFT 片选上拉（v0.8.2）：复位/启动期间 CS 不悬空，屏不会误收 Flash 总线上的数据', 'C270364')

# U4 (Ryan 2026-10-31): 16MB flash for calibration data, GigaDevice GD25Q128EQIGR (USON-8 4x4, 2.7-3.6V; VIO boots at
# 2.7V), bought on Taobao and consigned to JLC. Production 1.8V board needs GD25WQ128EQIGR. v0.8.2 had this as a text
# edit in the board/schematic only; now it lives in the generator.
for c in C:
    if c['ref'] == 'U4':
        c['value'] = 'GD25Q128EQIGR'
        c['lcsc'] = ''
        c['note'] = ('SPI Flash 128Mbit（16MB，存标定数据），兆易 GD25Q128EQIGR（USON-8 4×4，0.8mm 间距，2.7–3.6V），'
                     '淘宝买、客供给 JLC；散热焊盘悬空不接；第 7 脚 HOLD#/RESET#，R2 上拉。正式版 1.8V 要换 GD25WQ128EQIGR')

# ---- v0.9 (Ryan 2026-11-02, test-build thread + case s5): Sharp LS011B7DH03 over the whole board, PTS841 side key ----
# Board 33 x 14.5 R2. KiCad y runs DOWN, physical +Y runs UP (top view): KiCad y = 14.5 - board Y. So the -Y key side
# (case table "board y = 0") is KiCad y = 14.5 (bottom edge on screen); x is the same (x = 0 antenna end).
# Panel LS011B7DH03 (spec LD-29Y03): FPC leaves the +X short edge, contacts on the panel back; Figure 14-1 front view
# with the FPC pointing +X puts pin 1 at +Y. The U-fold under the panel keeps Y, so FPC pin 1 is at +Y (KiCad top) and
# lands on the J4 pad at KiCad y 5.0. Hirose FH34SRJ-10S-0.5SH is in the spec's Table 8-1 (top+bottom contact).
# Spec ch.10: DISP-VSS 560pF min, VDDA 1uF, VDD 1uF. EXTMODE = VDD (EXTCOMIN pin toggles COM).
BOARD_L = 38.0 - 5.0
BOARD_W = 33.0
BOARD_H = 14.5
HOLD_DOWN = []
LCD_X = (-0.1, 32.1)
BAT_X = (3.0, 28.0)
C[:] = [c for c in C if c['ref'] not in ('J1', 'J4', 'Q5', 'R20', 'R21', 'R15', 'R16', 'R17', 'R18', 'R19')
        and not c['ref'].startswith('TP')]
for c in C:
    r = c['ref']
    if r == 'U1':
        m9 = {'P1.13': 'LCD_EXTCOMIN', 'P2.07': 'LCD_DISP', 'P2.09': None}
        c['pins'] = [(n, nm, m9[nm] if nm in m9 else net) for n, nm, net in c['pins']]
    if r == 'J2':
        c['value'] = 'CHG_FPC'
        c['pins'] = [(1, '+5V', 'VBUS_IN'), (2, 'GND', 'GND'), (3, 'SW', 'BTN1_SHPHLD')]
        c['fp'] = ('swim', 'FPC_Pads_3P_P2.0')
        c['side'] = 'B'
        c['note'] = ('侧面 FPC 焊盘（底面 −Y 边，手焊，1.0×0.6）：3 = 侧键 SW（BTN1_SHPHLD，nPM1300 SHPHLD 内部上拉），'
                     '1 = 触点 +5V（经 D4 防反接到 VBUS），2 = GND；FPC 沿 −Y 侧壁下到底壳触点（机身 X −0.5 / 3.5），'
                     '侧键 Alps SKSWCFE010 焊在 FPC 上（s5b）')
    if r == 'J3':
        c['value'] = 'BATTERY 401225'
        c['fp'] = ('swim', 'Wire_Pads_2P')
        c['note'] = '电池引线焊盘（底面，手焊）：1 = B+，2 = B−；401225 带保护板，引线从电池 +X 端上来'
    if r == 'M1':
        c['value'] = 'BAR MOTOR 3x4x11'
        c['fp'] = ('swim', 'Motor_Lead_Pads')
        c['pins'] = [(1, '+', 'VSYS'), (2, '-', 'MOTOR-')]
        c['note'] = '长条马达引线焊盘（底面，手焊）：1 = +（VSYS），2 = −（Q1 漏极）；马达在板下 x 28.7–32.7'
    if r == 'R23':
        c['pins'] = two('LCD_SCS', 'GND')
        c['note'] = '屏片选下拉 100k（夏普 SCS 高有效，开机和读写 Flash 时屏不被选中）'
    if r == 'C14':
        c['value'] = '2.2uF'
        c['note'] = '屏 VDD 去耦（规格书第 10 章推荐 ≥1µF）'
    if r == 'D3':
        c['note'] = ('充电指示灯（nPM1300 LED0 灌电流）：v0.9 在屏下面，装好后看不到；调试时翻开屏可看充电状态，'
                     '不用跑程序')
    if r == 'Y1':
        pass
add('J4', 'FH34SRJ-10S-0.5SH(50)',
    [(1, 'SCLK', 'FLASH_SCK'), (2, 'SI', 'FLASH_SI'), (3, 'SCS', 'LCD_SCS'), (4, 'EXTCOMIN', 'LCD_EXTCOMIN'),
     (5, 'DISP', 'LCD_DISP'), (6, 'VDDA', 'VIO'), (7, 'VDD', 'VIO'), (8, 'EXTMODE', 'VIO'), (9, 'VSS', 'GND'),
     (10, 'VSSA', 'GND'), ('MP', 'MP', 'GND')],
    ('swim', 'Hirose_FH34SRJ-10S-0.5SH'), 'F', (21.6, 7.25, 90),
    '夏普 LS011B7DH03 屏座：Hirose FH34SRJ-10S-0.5SH(50)，0.5mm 10P 后翻盖、上下双接触、高 1.0（规格书表 8-1 推荐型号）；'
    '开口朝 +X，排线 U 形折回插入；第 1 脚在 +Y 侧（KiCad 上方）', 'C324723')
add('C18', '560pF', two('LCD_DISP', 'GND'), ('Capacitor_SMD', 'C_0201_0603Metric'), 'F', (18.3, 7.0, 0),
    '屏 DISP 对地电容（规格书第 10 章推荐 560pF；同时要求 DISP 上升时间 ≤50ns，所以不加大）', 'C49055471')
add('C19', '1uF', two('VIO', 'GND'), ('Capacitor_SMD', 'C_0402_1005Metric'), 'F', (18.3, 8.0, 0),
    '屏 VDDA 去耦（规格书第 10 章：1µF）')
# SW1 PTS841 removed 2026-11-03 (Ryan: side key on the side FPC, Alps SKSWCFE010 C255576, wired to J2-3)
add('D5', 'PESD5V0S1BL', two('BTN1_SHPHLD', 'GND'), ('Diode_SMD', 'D_SOD-882'), 'F', (14.9, 12.5, 180),
    '侧键线 ESD（同 D2 料号，双向 5V）：侧键在侧面 FPC 上贴着侧墙，SHPHLD 直进 nPM1300；放在 J2-3 正上方的顶面', 'C84374')
# test points: 2.54mm grid on the bottom (standard pogo-pin pitch), two rows of six, labelled on B.SilkS
TP9 = [('SWDIO', 'DIO'), ('SWDCLK', 'CLK'), ('NRESET', 'RST'), ('VIO', 'VIO'), ('GND', 'GND'), ('BTN1_SHPHLD', 'BTN'),
       ('VBAT', 'BAT'), ('VBUS', 'VBUS'), ('UART_TX', 'TX'), ('UART_RX', 'RX'), ('V3V0', '3V0'), ('GND', 'GND')]
TP_LABEL = {}
for i, (net, lab) in enumerate(TP9):
    x = 9.0 + (i % 6) * 2.54
    y = 5.98 if i < 6 else 8.52
    add(f'TP{i + 1}', net, [(1, '1', net)], ('TestPoint', 'TestPoint_Pad_D1.0mm'), 'B', (x, y, 0),
        '测试点（底面，2.54 间距，弹针治具/飞线）')
    TP_LABEL[f'TP{i + 1}'] = lab
POS9 = {
    'U1': (4.2, 7.25, 90), 'Y1': (6.8, 2.55, 0), 'C2': (5.15, 2.55, 90), 'C3': (8.45, 2.55, 90),
    'L1': (9.6, 5.6, 90), 'C1': (9.2, 8.3, 90),
    'U4': (13.0, 6.8, 0), 'R1': (10.6, 9.95, 0), 'C6': (16.0, 5.2, 90), 'R2': (16.0, 6.65, 90),
    'U3': (16.9, 2.0, 0), 'C4': (19.4, 1.2, 0), 'C5': (19.4, 2.4, 0), 'R3': (14.6, 1.2, 90), 'R4': (14.6, 2.65, 90),
    'J4': (21.85, 7.25, 90), 'R23': (17.5, 4.2, 90), 'C18': (17.5, 5.65, 90), 'C19': (17.5, 7.35, 90), 'C14': (17.5, 9.3, 90),
    # v0.9.1 (2026-11-10 layout review): L3 and C16 turned 180, C8 moved next to L3 (V3V0 side), C9 to the old C8 spot
    'U2': (28.25, 7.0, 270), 'L2': (29.4, 1.35, 0), 'L3': (26.6, 1.35, 180),
    'C16': (27.65, 3.13, 180), 'C9': (32.13, 6.32, 90), 'C7': (32.13, 3.35, 90), 'C8': (23.85, 1.5, 180), 'D3': (31.28, 11.0, 0),
    'C17': (24.3, 4.0, 180), 'R6': (24.3, 2.9, 180),
    'C15': (27.0, 10.9, 0), 'C10': (25.05, 11.1, 90), 'C11': (28.95, 11.1, 90), 'C13': (29.88, 11.1, 90),
    'R5': (23.87, 11.6, 0), 'TH1': (24.1, 12.75, 0), 'R9': (25.8, 12.9, 0),
    'Q1': (28.8, 13.0, 0), 'R13': (27.4, 13.3, 90), 'R14': (28.8, 13.9, 0), 'D1': (31.3, 13.0, 90),
    'D2': (20.0, 12.6, 0), 'R7': (20.0, 13.75, 0), 'D4': (22.0, 12.6, 0),
    'J2': (17.0, 13.6, 0), 'J3': (28.9, 7.25, 0), 'M1': (31.3, 7.25, 0),
}
for c in C:
    if c['ref'] in POS9:
        c['pos'] = POS9[c['ref']]
    if c['ref'] in ('J2', 'J3', 'M1') or c['ref'].startswith('TP'):
        c['side'] = 'B'
