# SDI12-LP-LowCost microcontroller interface

One PCB can serve as the recorder or a sensor on a half-duplex bus. A 2.5 V UART drives one shared data line through three transistors. All nodes share ground. Fit the central pull-down resistor (`R_PD`) at the recorder and leave it unpopulated at every sensor. Firmware determines which device may transmit. This is a design example for projects such as JPIoT.

The target is one recorder and ten or more sensors. The Windows terminal uses 1,200 baud. The higher rates below are design estimates for a private bus with matching firmware at both ends.

## Schematic

![Original schematic showing the 2.5 V UART, discrete transmit and receive paths, recorder pull-down and connector protection](../Img/sdi12-lp-schematic.png)

*Figure 1. The 5–9 V rail feeds the data driver at R1 and Q2. Provide the supply required by the sensors separately. DNI means “do not install.”*

### Transmit path

Q1 (BSS138) operates with its gate fixed at 2.5 V, its source connected to TX and its drain connected through R2 to the base of Q2. At UART idle, TX is high, Q1 has zero gate-to-source voltage and R1 holds Q2 off. With TX low, Q1 has 2.5 V of gate drive and pulls base current through R2. The PNP transistor Q2 then sources current onto SDI through D1 and R3. This produces a high bus voltage for a UART zero (space).

D1 reduces the unloaded high voltage by about one diode drop and blocks current from a positively driven bus back into Q2 or an unpowered transmitter. R3 limits the drive and short-circuit current. D2 diverts transients to ground. With a unidirectional TVS, negative pulses forward-bias the diode at roughly −0.7 V. Select a low-capacitance device (≤20 pF) because each node adds capacitance to the shared line.

### Receive path and standby

R4 and R5 feed the base of Q3. A high bus voltage turns Q3 on and pulls RX low. When the bus returns to ground, R6 pulls RX up to 2.5 V. A standard UART therefore receives the correct polarity and can see its own transmission. In idle, the three transistors are off and the recorder pull-down has essentially zero voltage across it. The ideal interface draws approximately 0 µA in that state. Actual standby current includes leakage.

| Receiver estimate from the design note | Value |
| --- | --- |
| Switching point at −40 / +25 / +85 °C | 2.66 / 2.19 / 1.71 V |
| Sensor input resistance, pull-down omitted | 248 kΩ near idle, about 205 kΩ at 5 V |
| Estimated Q3 currents at −40 °C and 3.5 V on SDI | 4.6 µA base, 73 µA collector |
| RX rise time constant with R6 | About 0.5 µs for a 15 pF input load |

The switching points use the divider ratio and assumed base-emitter voltages. Transistor gain, temperature, MCU input thresholds and loading determine the actual switching margin.

## Driver supply and bus voltage

| Driver rail | Expected behavior |
| --- | --- |
| 5.0 V | About 4.2 V unloaded, assuming a 0.1 V drop in Q2 and 0.7 V in D1. Allow for the additional drop across R3 under load. |
| 6.0 V | About 5.2 V unloaded with the same assumptions. Check the peak and the loaded high level over supply tolerance and temperature. |
| 6.5–9.0 V | The unloaded output can exceed the SDI-12 upper limit. The note estimates about 6 mA and 35 mW in D2 at 9 V **if** it holds the line near 5.5–6.2 V. The actual voltage and dissipation depend on its I–V curve, temperature, load and duty cycle. |

A TVS working-voltage rating specifies its stand-off voltage. It does not guarantee a regulated bus level at that voltage. For example, TI specifies a 5.5 V working voltage and at least 6 V breakdown for the **bidirectional** TPD1E10B06. Use the selected diode's DC and pulse ratings. A 10 V low-capacitance TVS is an option on a private 9 V system where every attached device tolerates the resulting signal. [TI TPD1E10B06 data sheet](https://www.ti.com/product/TPD1E10B06)

## Multidrop loading and SDI-12 interoperability

The recorder pull-down discharges the cable when a transmitter releases SDI. A smaller resistance shortens the falling edge and also draws more current during a high bit. A weak transmitter can therefore lose its high-level margin as receivers are added in parallel.

![Recorder pull-down and parallel sensor inputs, with a plot comparing the falling edges for three pull-down values](../Img/sdi12-lp-bus.png)

*Figure 2. Reconstruction of the missing bus illustration in the source PDF. The curves show a 5 V initial level discharging through the recorder pull-down into 5 nF of cable capacitance. The simplified model omits receiver loading and transistor storage time.*

SDI-12 v1.4 specifies a mark of −0.5 to 1.0 V, a space of 3.5 to 5.5 V, and a maximum slew rate of 1.5 V/µs. Section 3.1.2 requires an active source resistance above 1 kΩ and below 2 kΩ and an inactive resistance to ground of 160–360 kΩ **for each device, including the recorder**. The sensor receiver estimate fits the inactive range. The fitted recorder pull-down and the nominal 470 Ω transmitter fall outside the respective ranges. The standard also specifies a separate 9.6–16 V sensor supply under its rated load. Treat operation with commercial sensors as an interoperability case requiring verification. [SDI-12 specification, sections 3.1–3.3](https://www.sdi-12.org/specification.php)

### Choosing the recorder pull-down

The design note gives the following **estimates**. The high-voltage columns compare ten-node loads with a weak third-party transmitter (5 V unloaded, 2 kΩ source) and the example transmitter (470 Ω). The speed columns use a lightly loaded bus, where there are fewer parallel paths to discharge the cable. They assume about 100 pF/m, low-capacitance protection and a fall time plus transistor storage time of at most 20% of a bit period.

| Recorder R_PD | Recorder input | High, third-party TX | High, example TX | 10 m / 1.2 nF | 50 m / 5 nF | 100 m / 10 nF |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 kΩ | 9.5 kΩ | 3.85 V | 4.84 V | 19,200 baud | 4,800 baud | 2,400 baud |
| 6.8 kΩ | 6.6 kΩ | 3.59 V | 4.74 V | 19,200 | 4,800 | 2,400 |
| 4.7 kΩ | 4.6 kΩ | 3.28 V | 4.60 V | 19,200–31,200 | 9,600 | 4,800 |
| 2.2 kΩ | 2.2 kΩ | 2.49 V | 4.16 V | 38,400 | 19,200 | 9,600 |

For mixed sensors, the note favors 10 kΩ. Its 6.8 kΩ case leaves only 90 mV above the minimum space level. For these two rows the note also lists more conservative rates of 9,600, 2,400 and 1,200 baud at 10, 50 and 100 m respectively. Standard SDI-12 communication uses 1,200 baud at every length.

With the example transmitters throughout, the design target is 9,600 baud at 50 m with 4.7 kΩ, or at 100 m with 2.2 kΩ. An optional switched 2.7 kΩ branch in parallel with a permanent 10 kΩ gives approximately 2.13 kΩ when enabled. Use a ground-side switch rated for the bus voltage if the MCU GPIO cannot tolerate SDI levels. Verify high voltage at maximum load and falling edges at minimum load on the intended cable.

## Bill of materials

| Ref. | Part or value | Package / selection notes |
| --- | --- | --- |
| Q1 | BSS138 or DMG1012T | SOT-23 or SOT-523 depending on part. Select a variant with maximum threshold ≤1.5 V and check on-state drive at 2.5 V. The note excludes the 2N7002. |
| Q2 | BC857C | SOT-23 PNP driver. The C gain group provides base-drive margin. |
| Q3 | BC847C | SOT-23 NPN receiver. The note selects group C (nominal group minimum gain 420 at the specified data-sheet test point) for the high-impedance divider and cold operation. |
| D1 | BAS16 or 1N4148W | Fast silicon switching diode. Match package and pinout to the selected part. |
| D2 | 5.5 V low-capacitance TVS | Use a unidirectional variant for the negative clamp shown. Check the exact PESD-series suffix, capacitance and footprint. The bidirectional TI example has different negative clamping. An SMAJ5.0A-class device can add nanofarads. |
| R1, R2 | 10 kΩ each | 0603. Q2 base pull-up and series base resistor. |
| R3 | 470 Ω | 0603. Output current limiting. The source suggests 1 kΩ as an alternative. Verify the complete active output resistance against the specified range. |
| R4, R5 | 180 kΩ, 68 kΩ | 0603. High-impedance input divider. |
| R6 | 33 kΩ | 0603. RX pull-up to 2.5 V. |
| R_PD | Recorder per table above. Sensor DNI. | 0603. Fit once per bus. |
