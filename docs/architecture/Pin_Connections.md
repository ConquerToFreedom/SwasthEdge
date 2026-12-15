**This is your SwasthEdge wiring reference for the NUCLEO-F446RE**, based on our latest shared firmware. It uses four LEDs, an active-low relay controlled by **PB7**, and an L298N driving one motor.

**Disconnect USB and the SMPS before changing connections.**

### 1. STM32 pin reference

Use the **CN7 and CN10 Morpho headers**.

| Purpose | STM32 pin | Morpho connection |
|---|---|---|
| I2C clock — all sensors | PB8 | **CN10 pin 3** |
| I2C data — all sensors | PB9 | **CN10 pin 5** |
| Green LED | PB4 | **CN10 pin 27** |
| Yellow LED | PB5 | **CN10 pin 29** |
| Orange LED | PC7 | **CN10 pin 19** |
| Red LED | PA0 | **CN7 pin 28** |
| Relay control | PB7 | **CN7 pin 21** |
| Potentiometer wiper | PC0 | **CN7 pin 38** |
| SD card clock | PA5 | **CN10 pin 11** |
| SD card MISO | PA6 | **CN10 pin 13** |
| SD card MOSI | PA7 | **CN10 pin 15** |
| SD card chip select | PA4 | **CN7 pin 32** |
| 3.3 V supply | 3V3 | **CN7 pin 16** |
| Common ground | GND | **CN7 pin 20** |

These header mappings are from ST’s Nucleo-64 manual. **CN10 pin 3 means physical pin 3 of CN10, not Arduino D3.** [User manual](https://www.st.com/resource/en/user_manual/um1724-stm32-nucleo64-boards-mb1136-stmicroelectronics.pdf?utm_source=chatgpt.com)

### 2. Power supplies

You have two power paths.

| From | Connect to |
|---|---|
| Laptop USB | Nucleo ST-LINK USB connector |
| SMPS **12 V DC positive** | Buck **IN+** |
| SMPS **DC negative** | Buck **IN−** |
| Buck **OUT+**, adjusted to **5.0 V** | Relay **VCC** |
| Buck **OUT+ 5 V** | L298N **5V logic terminal** |
| Buck **OUT−** | Common GND |

Connect these grounds together:

- Nucleo GND.
- Sensor GND rail.
- Buck OUT−.
- Relay GND.
- L298N GND.
- Motor power-source negative.

Keep the motor’s high-current return wire connected directly to the power supply ground, rather than passing it through the sensor breadboard rail.

**Keep the Nucleo USB-powered. Do not connect the external buck output to its 3V3 pin.**

### 3. INA226 and monitored sensor rail

Call the rail after the INA226 **“monitored 3.3 V rail.”**

| From | Connect to |
|---|---|
| Nucleo 3V3 — CN7 pin 16 | INA226 **VIN+** |
| INA226 **VIN−** | Monitored 3.3 V rail |
| INA226 **VCC** | Monitored 3.3 V rail |
| INA226 **GND** | Common GND |
| INA226 **SCL** | PB8 — CN10 pin 3 |
| INA226 **SDA** | PB9 — CN10 pin 5 |

The INA226 measures the current used by this sensor rail. **The separately powered motor is outside this measurement path.**

### 4. SHT31, OLED and RTC

| Module terminal | Connect to |
|---|---|
| SHT31 VCC | Monitored 3.3 V rail |
| SHT31 GND | Common GND |
| SHT31 SCL | PB8 — CN10 pin 3 |
| SHT31 SDA | PB9 **through the disconnect switch** |
| OLED VCC | Monitored 3.3 V rail |
| OLED GND | Common GND |
| OLED SCL | PB8 — CN10 pin 3 |
| OLED SDA | PB9 — CN10 pin 5 |
| DS3231 VCC | Monitored 3.3 V rail |
| DS3231 GND | Common GND |
| DS3231 SCL | PB8 — CN10 pin 3 |
| DS3231 SDA | PB9 — CN10 pin 5 |

For I2C pull-ups, use approximately **4.7 kΩ from SDA to 3.3 V** and **4.7 kΩ from SCL to 3.3 V** if suitable pull-ups are not already fitted.

### 5. Four state LEDs

Each LED needs its **own 330 Ω resistor**.

| LED | Connection |
|---|---|
| Green — Normal | **CN10 pin 27 → 330 Ω → LED anode** |
| Yellow — Warning | **CN10 pin 29 → 330 Ω → LED anode** |
| Orange — Degraded | **CN10 pin 19 → 330 Ω → LED anode** |
| Red — Critical | **CN7 pin 28 → 330 Ω → LED anode** |
| All LED cathodes | Common GND |

The anode is normally the long leg. The cathode is normally the short leg or the side marked by the flat edge.

### 6. Relay control connections

Your relay module has two separate groups of terminals.

**Three small control pins**

| Relay pin | Connect to |
|---|---|
| VCC | Buck 5 V OUT+ |
| GND | Common GND |
| IN | **PB7 / CN7 pin 21 through a 1 kΩ resistor** |

This matches the latest shared code using **PB7 as an open-drain output without an internal pull-up**.

| Control action | Relay result |
|---|---|
| PB7 pulls IN LOW | Relay energizes; COM connects to NO |
| PB7 releases IN | Relay de-energizes; COM disconnects from NO |

**Three screw terminals**

| Terminal | Meaning |
|---|---|
| COM | Common switching contact |
| NO | Normally open — disconnected from COM when relay is unpowered |
| NC | Normally closed — connected to COM when relay is unpowered |

**None of these three screw terminals is GND.** Identify them from the board markings. In your earlier photo with the screw terminals at the top, they were **left NC, middle COM, right NO**.

### 7. Relay contacts and motor power

Use the relay to interrupt the **L298N motor supply**, while its 5 V logic supply stays connected.

| From | Connect to |
|---|---|
| Motor power-source positive | Relay **COM** |
| Relay **NO** | L298N **VS / +12V motor-supply terminal** |
| Relay **NC** | Leave unused |
| Motor power-source negative | L298N **GND / common GND** |

**The motor supply voltage must match your motor’s rating.** Use the SMPS’s direct 12 V here only if your motor is rated for it. The L298N terminal labelled “12V” does not mean every connected motor should receive 12 V.

### 8. L298N connections

The L298 has separate motor and logic supplies. Its control inputs accept a 3.3 V HIGH signal. [Dual full-bridge driver](https://www.st.com/resource/en/datasheet/l298.pdf?utm_source=chatgpt.com#page=5)

| L298N terminal | Connection |
|---|---|
| VS / +12V | Relay NO, as above |
| GND | Common GND |
| 5V | Buck regulated 5 V OUT+ |
| OUT1 | Motor wire 1 |
| OUT2 | Motor wire 2 |
| IN1 | Nucleo 3.3 V |
| IN2 | Common GND |
| ENA | **Keep its enable jumper installed** |
| IN3 | Common GND |
| IN4 | Common GND |
| ENB | Remove jumper; connect **ENB signal pin** to GND |
| OUT3 and OUT4 | Leave unused |

**Remove the separate “5V-EN” onboard-regulator jumper when feeding external 5 V into the L298N’s 5V terminal.** This is different from the ENA jumper.

This fixed wiring needs no L298N direction-control code. The relay switches motor power. When disconnected, the motor **coasts to a stop**.

### 9. Fault-injection switches

**Switch 1 — SHT31 disconnect**

| From | Connect to |
|---|---|
| PB9 — CN10 pin 5 | One side of switch |
| Other side of switch | SHT31 SDA |

Only the SHT31 SDA branch passes through this switch. OLED, INA226 and RTC SDA remain directly connected to PB9.

**Switch 2 — abnormal current**

| From | Connect to |
|---|---|
| Monitored 3.3 V rail | One end of **120 Ω resistor** |
| Other resistor end | One side of switch |
| Other side of switch | Common GND |

Use a **¼ W or higher-rated resistor**. Closing the switch adds load to the monitored rail.

**Optional potentiometer — simulated drift**

| Potentiometer terminal | Connection |
|---|---|
| Outer terminal 1 | Monitored 3.3 V rail |
| Outer terminal 2 | Common GND |
| Middle terminal / wiper | **PC0 — CN7 pin 38** |

The shared firmware reads **PC0**, rather than the PA1 mentioned in the original wiring plan. Drift injection only operates when enabled in firmware.

### 10. SD card — if retained in your prototype

| SD module pin | Connection |
|---|---|
| VCC | Supply specified for your particular module |
| GND | Common GND |
| SCK | PA5 — CN10 pin 11 |
| MISO | PA6 — CN10 pin 13 |
| MOSI | PA7 — CN10 pin 15 |
| CS | PA4 — CN7 pin 32 |

Use a **3.3 V-compatible SPI interface**. Module supply requirements vary. Physical wiring alone does not confirm that SD logging is implemented.

**RS485 and the MOSFET supply-sag circuit are excluded from this reference because you said they were not connected.**