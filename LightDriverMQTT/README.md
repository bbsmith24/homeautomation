# LightDriverMQTT

Windows test app (.NET 10, Windows Forms) that sends [ChristmasLights](../ChristmasLights/README.md)
commands from a PC: a built-in test pattern on a timer, single lights, or a pattern you type in.
It isn't firmware and isn't needed to run the lights.

## Building

1. Copy `LightDriverMQTT/Secrets.example.cs` to `Secrets.cs` in the same folder and fill in the
   broker address, port, user and password. `Secrets.cs` is git-ignored; the example file is left out of the build.
2. Open `LightDriverMQTT.slnx` in Visual Studio and run it, or run
   `dotnet run --project LightDriverMQTT/LightDriverMQTT` from this folder.

## What it sends

Everything goes to `MQTTXMAS/Command`: three 16-character `0`/`1` fields separated by spaces, one per
controller, e.g. `1010101010101010 0000000011111111 1111111111111111`. Each ChristmasLights
controller uses the field picked by **Message segment** on its setup page. See
[ChristmasLights and LightDriverMQTT](../README.md#christmaslights-and-lightdrivermqtt) in the top-level README.

## Using it

| Control | Does |
|---|---|
| **Disconnected** / **Connected** | Click to connect. Red when disconnected, green when connected. If the connection drops it turns red and retries after 1, 2, 5, 10, then every 30 s. Closing the app disconnects cleanly. |
| **Start Timer** / **Stop Timer** | Sends the test pattern below, one frame per **Delay** (10-5000 ms). Green while running. If the connection drops it keeps running and carries on once reconnected. |
| Pattern box and **Publish** | Sends the typed pattern: three 16-digit `0`/`1` fields, any spacing. Anything else is refused with a message. |
| **01** - **16** | Light one output on the first controller; the other two controllers are sent all off. Only one is lit at a time; clicking the lit one turns it off. |
| **increment 1** | Each click lights the next output on the first controller, 1 to 16, then all off. |

Publishing anything by hand (**Publish**, **01**-**16**, **increment 1**) stops the timer, so it
doesn't overwrite the pattern on its next frame.

The test pattern:

- First controller: one light walking from output 16 to 1, alternating lights (4 frames each way),
  each half on (4 frames each), filling from 16 to 1 and emptying from 16 to 1, then a blank frame:
  64 frames in all.
- Second controller: one light walking from output 16 to 1, then a blank frame (17 frames).
- Third controller: one light walking from output 1 to 16, then a blank frame (17 frames).

## Known quirks

- Buttons **09**-**16** light outputs in reverse: **09** lights output 16 and **16** lights output 9.
  **01**-**08** match their outputs.
- The timer starts at 500 ms per frame although **Delay** shows 250; it takes the box's value once you change it.
- The first click of **increment 1** sends all off; output 1 lights on the second click.
- **increment 2** and **increment 3** do nothing yet.
- **01**-**16** and **increment 1** don't check the connection first: if you're not connected they
  start the reconnect loop instead of showing the "Connect to the MQTT broker" message.
- The project references the MQTTnet packages, but only HiveMQtt is used.
