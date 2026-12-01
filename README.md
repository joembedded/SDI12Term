# SDI12Term

A Windows terminal for setting up SDI-12 sensors on a COM port. Send commands, scan addresses, check CRC-protected data replies and log measurements.

## Run on Windows

1. [Download SDI12Term.exe](./SDI12Term.exe?raw=1) and save it in a writable folder. The standalone executable is in the repository root.
2. Connect a powered sensor through an SDI-12 interface that echoes transmitted characters. The [PC adapter](#pc-adapter) below works with an RS-232 port or a USB-to-RS-232 adapter. Find the COM number in Windows Device Manager under **Ports (COM & LPT)**.
3. Double-click the executable for COM1. If opening COM1 fails, the terminal lists detected ports and prompts for a number. To open COM3 directly, run the following in PowerShell from the download folder.

```powershell
.\SDI12Term.exe -c3
```

Ports COM1 through COM255 are supported. Use `--help` for command-line help. The terminal uses 1,200 baud, seven data bits, even parity and one stop bit (7E1).

## Talk to a sensor

With a **single sensor** connected, type `?!` to discover its address. Typing `!` sends the command immediately with a leading break. On a multidrop bus, address each sensor individually so only one responds. The following examples use a pressure and temperature sensor at address 5.

| Command | Example reply | Meaning |
| --- | --- | --- |
| `?!` | `5` | The single connected sensor has address 5. |
| `5I!` | `513STS AG  4900001.51157252` | Address 5, SDI-12 version 1.3, followed by vendor, model, version and sensor-specific information. |
| `5M!` | `50012` | Two values will be ready within one second. |
| `5D0!` | `5+0.00180+26.15` | Read the data after the reported wait or the sensor's service request. For this sensor, the values are 0.00180 bar and 26.15 °C. |

Replies end in `<CR><LF>`. For sensors supporting CRC, start a measurement with `5MC!` and read the result with `5D0!`. The terminal checks a recognized three-character CRC on the data reply. Use **Tab**, then **S** to scan addresses 0–9. Letter addresses can be queried manually. Press **Esc** to exit. [SDI-12 protocol specification](https://www.sdi-12.org/specification.php)

## Log measurements

Press **Tab**, then **L**. Enter a space-separated command list, a period of at least five seconds and an optional header. The default sequence is `0M! *1 0D0!`. Substitute the sensor's address and adjust the pause to match its measurement time. For example, `5M! *1 5D0!` starts a measurement at address 5, waits one second and reads its data. A pause can be 0–60 seconds. Press **Esc** to stop logging and return to the terminal.

The logger appends to `logfile.dat` in the working directory. If the file already exists, press Enter at the deletion prompt to keep it. Each row starts with a sample number followed by the replies in command order.

```text
# Date:13 11 2024 16:40, Cmd:'0M1! *1 0D0!' Period(sec):60
# Comment: Temperature and supply voltage
0 00012 0+16.906+6.37
1 00012 0+16.914+6.33
```

## PC adapter

The original adapter uses a female DE-9 connector, a series resistor and diode on TX, a pull-down and a 5.1 V clamp on the data line. Connect RX to the shared data line for local echo and connect the sensor and adapter grounds. Supply sensor power separately according to its data sheet. The circuit expects **RS-232 signal levels**.

![PC adapter schematic showing DE-9 pins 2, 3 and 5 and the separate sensor supply](Img/connector.jpg)

### Alternative: USB laboratory adapter (3.3 V / 5 V TTL)

For short laboratory connections between a USB-UART master and several Arduino-compatible MCU boards, this two-IC interface provides an inexpensive single-wire half-duplex bus with local echo. Use a 5 V USB supply and a TTL UART, **not an RS-232 port**. Fit the 4.7 kΩ pull-down only at the master. A 10 kΩ series resistor protects the Schmitt-trigger input against transient currents. Select the TVS/clamp circuit to keep the actual positive input voltage at or below 5.5 V; a 5.5 V TVS stand-off rating alone is not sufficient.

![USB laboratory adapter schematic with AHCT driver and LVC Schmitt-trigger receiver](Img/usb-lab-adapter.svg)

Designed for private buses at 9,600 baud and approximately 0–10 m total wiring (analytical estimate, not bench-tested). This is not a standards-compliant SDI-12 interface. The current SDI12Term software uses 1,200 baud (7E1); 9,600 baud requires matching software/firmware. See the [hardware note and cable-length calculations](docs/low-cost-interface.md#usb-laboratory-adapter--9600-baud-private-bus).

## Microcontroller interface

For a **2.5 V microcontroller UART**, the SDI12-LP-LowCost example uses the same PCB for a recorder and a sensor. The hardware note includes the schematic, transmit and receive paths, protection, component list, and pull-down selection for mixed sensors and faster private buses. [Read the illustrated hardware note](docs/low-cost-interface.md).

## Build from source

Open `SDI12Term.sln` in Visual Studio 2022 with **Desktop development with C++**, the v143 toolset and a Windows SDK installed. Select **Release | x86** and build the solution. Alternatively, run this command in a Developer PowerShell for Visual Studio.

```powershell
msbuild SDI12Term.sln /p:Configuration=Release /p:Platform=x86
```

Run `.\Release\SDI12Term.exe` after building. The x86 release links the C runtime statically so the single executable can be copied to another Windows PC. When updating the distributed executable, also copy the x86 release build to the repository root.

## Related hardware and acknowledgments

[Open-SDI12-Blue](https://github.com/joembedded/Open-SDI12-Blue) is a companion project for building a low-power Bluetooth SDI-12 sensor.

![Open-SDI12-Blue sensor module](Img/module_k_0v1.jpg)

The original project reports tests with TerraTransfer environmental sensors, GeoPrecision matric potential sensors, STS pressure sensors and Delta-T soil moisture sensors. [TerraTransfer](https://terratransfer.org/) · [GeoPrecision](https://www.plantsensor.de/) · [STS](https://stssensors.com/) · [Delta-T](https://delta-t.co.uk/an-introduction-to-sdi-12/)

TerraTransfer GmbH in Bochum, Germany, sponsored and supported the project.

![TerraTransfer](Sponsors/TerraTransfer.jpg)

Released under the [MIT License](LICENSE).
