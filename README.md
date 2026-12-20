# Simple-ESP32-Smart-Home-MQTT

A lightweight ESP32 smart home demo with a keypad panel, room controller, and browser-based MQTT dashboard.

## Disclosure

The code and documentation in this project were generated, edited, and debugged with AI assistance, though I wired up the circuits and Wokwi layouts myself.

## Note on Public Demo Security

Because this project uses a public broker and shared demo topic prefix, anyone with the dashboard URL can send commands while your Wokwi simulation is running.

## Links

- **Wokwi Simulation (Keypad):** https://wokwi.com/projects/481851697521885185
- **Wokwi Simulation (Room Controller):** https://wokwi.com/projects/481851703759867905
- **Live Dashboard (GitHub Pages):** https://ekvworkbench.github.io/Simple-ESP32-Smart-Home-MQTT/dashboard/

## Repository Structure

- `keypad_panel/keypad_panel.ino` — ESP32 keypad panel sketch
- `keypad_panel/diagram.json` — Wokwi wiring diagram for the keypad panel
- `room_controller/room_controller.ino` — ESP32 room controller sketch (temperature, lock, light, cooling)
- `room_controller/diagram.json` — Wokwi wiring diagram for the room controller
- `dashboard/index.html` — Browser-based MQTT control dashboard

## MQTT Configuration

- **Broker:** `broker.emqx.io` (WebSockets over TLS on port `8084` for the dashboard)
- **Topic Prefix:** `ekv_demo_2026_7741/`
