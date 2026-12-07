# GreenHouse Agro ESP32/Wokwi project for VS Code

This folder contains the corrected ESP32 firmware, Wokwi circuit, and PlatformIO configuration.

## Download and open in VS Code

1. Extract the ZIP file.
2. Open the extracted `iot_project` folder in Visual Studio Code.
3. Install the **PlatformIO IDE** extension.
4. Install the **Wokwi for VS Code** extension if you want to run the simulator from VS Code.
5. Open the folder, not only an individual file.

## Build the project

Open the VS Code terminal in this folder and run:

```bash
pio run
```

If `pio` is not recognized, install the PlatformIO IDE extension, restart VS Code, and use the PlatformIO terminal. The build output should be:

```text
.pio/build/esp32dev/firmware.bin
.pio/build/esp32dev/firmware.elf
```

## Run Wokwi from VS Code

After the build succeeds:

1. Open `diagram.json`.
2. Press `F1`.
3. Select **Wokwi: Start Simulator**.
4. Open the serial monitor at `115200` baud.

The project uses these Wokwi equivalents:

- BME280: temperature and humidity equivalent for the SHT31
- Photoresistor: light equivalent for the VEML7700
- Potentiometer: CO2 input equivalent for the SCD41
- PIR: presence equivalent for the LD2410

## Wi-Fi and MQTT

The firmware connects automatically to Wokwi Wi-Fi:

```cpp
WiFi.begin("Wokwi-GUEST", "", 6);
```

It then connects to the public MQTT broker:

```text
Broker: broker.hivemq.com
Port: 1883
Telemetry: greenhouse_demo_oussema/smartac/telemetry
Commands: greenhouse_demo_oussema/smartac/command
Status: greenhouse_demo_oussema/smartac/status
```

This is intentionally configured for the hosted Wokwi project and the GreenHouse backend. The public topic prefix is specific to this project; use a unique prefix if you publish publicly.

## Connect to GreenHouse Agro

Because hosted Wokwi cannot normally access a broker running at `127.0.0.1` on your computer, use the same public broker in the backend.

From the GreenHouse backend folder, create or update `.env` with:

```env
PORT=3000
MQTT_HOST=broker.hivemq.com
MQTT_PORT=1883
MQTT_USER=
MQTT_PASSWORD=
MQTT_TELEMETRY_TOPIC=greenhouse_demo_oussema/smartac/telemetry
MQTT_COMMAND_TOPIC=greenhouse_demo_oussema/smartac/command
```

Then start the backend:

```bash
cd greenhouse
npm install
npm run dev
```

If your project uses pnpm instead:

```bash
corepack pnpm install
corepack pnpm dev
```

Check the MQTT connection:

```bash
curl http://localhost:3000/api/health
```

The response should contain:

```json
{
  "mqtt": {
    "configured": true,
    "connected": true
  }
}
```

## Test MQTT messages

Subscribe to telemetry:

```bash
mosquitto_sub -h broker.hivemq.com -p 1883 -t 'greenhouse_demo_oussema/smartac/telemetry' -v
```

Subscribe to commands:

```bash
mosquitto_sub -h broker.hivemq.com -p 1883 -t 'greenhouse_demo_oussema/smartac/command' -v
```

When the Wokwi simulation is running, telemetry is published approximately every five seconds. When the dashboard sends `AUTO`, `OFF`, `COOL`, `ECO`, or `DRY`, the ESP32 receives the command through the command topic.

## Important local Docker note

Your Docker Mosquitto broker at `127.0.0.1:1883` works for a physical ESP32 on the same network only if the broker is exposed on your computer's LAN address and firewall rules allow it. Hosted Wokwi cannot directly reach your computer's localhost broker. For hosted Wokwi, configure both firmware and backend to use the same public broker as shown above.
