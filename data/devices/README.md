# Device Profiles (`data/devices/`)

Each `.json` file in this folder defines a supported MIDI controller so EasyMIDI can display human-readable control names (e.g. `Button 1`) and automatically drive LEDs and encoder rings.

## JSON Schema

```json
{
  "id": "behringer-x-touch-mini",
  "name": "BEHRINGER X-TOUCH MINI",
  "match": ["X-TOUCH MINI"],
  "setup_hint": "Use Standard mode (not MC).",
  "default_channel": 11,
  "layers": ["A", "B"],
  "controls": [
    {
      "id": "button_1",
      "label": "Button 1",
      "type": "button",
      "layer": "A",
      "input": { "msg": "note", "number": 8 },
      "led": { "msg": "note", "number": 8, "states": { "off": 0, "on": 1, "blink": 2 } }
    },
    {
      "id": "enc1_turn",
      "label": "Encoder 1 (turn)",
      "type": "encoder",
      "layer": "A",
      "input": { "msg": "cc", "number": 1 },
      "ring": { "msg": "cc", "number": 1, "range": [0, 127] }
    },
    {
      "id": "fader",
      "label": "Fader",
      "type": "fader",
      "layer": "A",
      "input": { "msg": "cc", "number": 9 }
    }
  ]
}
```

## Field Reference

| Field | Description |
|---|---|
| `id` | Unique lowercase identifier (matches filename). |
| `name` | Display name shown in the EasyMIDI dock. |
| `match` | Array of case-insensitive substrings matched against MIDI port names. |
| `setup_hint` | Optional setup note for the user (e.g. device mode). |
| `default_channel` | 1-based MIDI channel (`1..16`) used for LED/ring output. |
| `layers` | Optional list of hardware layers (e.g. `["A", "B"]`). |
| `controls` | Array of hardware controls (`button`, `encoder`, or `fader`). |
| `controls[].input` | Incoming MIDI message (`"msg": "note" \| "cc"`, `"number": 0..127`). |
| `controls[].led` | Optional LED output (`note` + `states` for `off`/`on`/`blink`). |
| `controls[].ring` | Optional encoder LED ring output (`cc` + `range`). |

## Adding a New Device

1. Create a new `<vendor>-<model>.json` file in `data/devices/` (or write a generator script in `tools/`).
2. Restart OBS Studio — EasyMIDI loads all `*.json` files in `data/devices/` automatically without recompiling.
3. Open **Docks → EasyMIDI** and select your MIDI port to verify auto-detection and the live monitor.
