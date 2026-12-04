//-----------------------------------------------------------------------------
// TOiRE-FADE — Cubase MIDI Remote Driver Script (API v1)
//
// Author: KianaMirayi
// Repo  : https://github.com/KianaMirayi/TOiRE-FADE
//
// Binds TOiRE-FADE directly to Cubase's currently mouse-selected track
// (mTrackSelection.mMixerChannel) — removing legacy Mackie Control's 8-track
// bank limit so clicking ANY track (Audio, Instrument, Group, FX, Output Bus)
// immediately follows on the Resona Box with exact live dB & 14-bit fader sync.
//
// Install path:
//   Documents\Steinberg\Cubase\MIDI Remote\Driver Scripts\Local\livtra\toire_fade\livtra_toire_fade.js
//-----------------------------------------------------------------------------

var midiremote_api = require('midiremote_api_v1')

var deviceDriver = midiremote_api.makeDeviceDriver('LIVTRA', 'TOiRE_FADE', 'KianaMirayi')

var midiInput = deviceDriver.mPorts.makeMidiInput()
var midiOutput = deviceDriver.mPorts.makeMidiOutput()

deviceDriver.makeDetectionUnit().detectPortPair(midiInput, midiOutput)
    .expectInputNameContains('Resona Box')
    .expectOutputNameContains('Resona Box')

//-----------------------------------------------------------------------------
// Helpers: FP8 / TOiRE-FADE SysEx & LED feedback
//-----------------------------------------------------------------------------

function sendLed(activeDevice, note, on) {
    midiOutput.sendMidi(activeDevice, [0x90, note & 0x7F, on ? 0x7F : 0x00])
}

function sendFp8Text(activeDevice, strip, line, text) {
    var msg = [0xF0, 0x00, 0x01, 0x06, 0x02, 0x12, strip & 7, line & 3, 0x00]
    var s = text ? String(text) : ''
    for (var i = 0; i < s.length && i < 12; ++i) {
        var code = s.charCodeAt(i)
        if (code >= 0x20 && code <= 0x7E) {
            msg.push(code)
        }
    }
    msg.push(0xF7)
    midiOutput.sendMidi(activeDevice, msg)
}

function sendFader14(activeDevice, strip, raw14) {
    var v = Math.round(raw14)
    if (v < 0) {
        v = 0
    } else if (v > 16383) {
        v = 16383
    }
    midiOutput.sendMidi(activeDevice, [
        0xF0, 0x00, 0x01, 0x06, 0x02, 0x14,
        strip & 7,
        v & 0x7F,
        (v >> 7) & 0x7F,
        0xF7
    ])
}

function sanitizeTrackName(raw) {
    if (!raw) {
        return 'Track'
    }
    var s = String(raw)
    var out = ''
    var prevSpace = true
    for (var i = 0; i < s.length; ++i) {
        var c = s.charCodeAt(i)
        if (c >= 0x21 && c <= 0x7E) {
            out += s.charAt(i)
            prevSpace = false
        } else if (c === 0x20 && !prevSpace) {
            out += ' '
            prevSpace = true
        }
    }
    out = out.replace(/^\s+|\s+$/g, '')
    if (!out) {
        return 'Track'
    }
    if (out.length > 10) {
        out = out.substring(0, 10)
    }
    return out
}

function formatDb7(displayValue) {
    if (!displayValue) {
        return '--- dB'
    }
    var s = String(displayValue).replace(',', '.').replace(/^\s+|\s+$/g, '')
    var lower = s.toLowerCase()
    if (lower.indexOf('oo') !== -1 || lower.indexOf('inf') !== -1 || s.indexOf('\u221E') !== -1) {
        return '-inf dB'
    }
    var m = s.match(/[-+]?\d+(?:\.\d+)?/)
    if (!m) {
        return '--- dB'
    }
    var v = parseFloat(m[0])
    if (isNaN(v) || v <= -90.0) {
        return '-inf dB'
    }
    if (Math.abs(v) < 0.05) {
        return '0.0 dB'
    }
    var txt = v.toFixed(1)
    if (v > 0) {
        return v >= 10.0 ? ('+' + txt + 'dB') : ('+' + txt + ' dB')
    }
    return v <= -10.0 ? (txt + 'dB') : (txt + ' dB')
}

//-----------------------------------------------------------------------------
// Surface Layout & MIDI Bindings (mirrors TOiRE-FADE Box App)
//-----------------------------------------------------------------------------

var surface = deviceDriver.mSurface

// Decorative hardware silhouette in Cubase MIDI Remote pane
surface.makeBlindPanel(0, 0, 10, 5)

// E2 Turn: 14-bit Fader (Pitch Bend Ch 1) + Fader Touch (Note 0x68)
var fader = surface.makeFader(7, 0.5, 2, 4).setTypeVertical()
fader.mSurfaceValue.mMidiBinding
    .setInputPort(midiInput)
    .bindToPitchBend(0)

if (fader.mSurfaceValue.mTouchState) {
    var faderTouch = surface.makeCustomValueVariable('FaderTouch')
    faderTouch.mMidiBinding
        .setInputPort(midiInput)
        .bindToNote(0, 0x68)
    fader.mSurfaceValue.mTouchState.bindTo(faderTouch)
}

// E1 Click: Solo (0x08) / Mute (0x10)
var btnSolo = surface.makeButton(1, 0.5, 1.5, 1)
btnSolo.mSurfaceValue.mMidiBinding.setInputPort(midiInput).bindToNote(0, 0x08)

var btnMute = surface.makeButton(3, 0.5, 1.5, 1)
btnMute.mSurfaceValue.mMidiBinding.setInputPort(midiInput).bindToNote(0, 0x10)

// E1 Turn: Rewind (0x5B) / Fast-Forward (0x5C) — momentary held switches
var btnRewind = surface.makeButton(1, 2, 1.5, 1)
btnRewind.mSurfaceValue.mMidiBinding.setInputPort(midiInput).bindToNote(0, 0x5B)

var btnForward = surface.makeButton(3, 2, 1.5, 1)
btnForward.mSurfaceValue.mMidiBinding.setInputPort(midiInput).bindToNote(0, 0x5C)

// E1 Long: Cycle / Loop (0x56)
var btnCycle = surface.makeButton(5, 2, 1.5, 1)
btnCycle.mSurfaceValue.mMidiBinding.setInputPort(midiInput).bindToNote(0, 0x56)

// E2 Click: Play (0x5E) / Stop (0x5D)
var btnStop = surface.makeButton(1, 3.5, 1.5, 1)
btnStop.mSurfaceValue.mMidiBinding.setInputPort(midiInput).bindToNote(0, 0x5D)

var btnPlay = surface.makeButton(3, 3.5, 1.5, 1)
btnPlay.mSurfaceValue.mMidiBinding.setInputPort(midiInput).bindToNote(0, 0x5E)

// Feedback-only host state mirrors (Record LED + Track Automation Read/Write)
var varRecord = surface.makeCustomValueVariable('RecordState')
var varAutoRead = surface.makeCustomValueVariable('AutoReadState')
var varAutoWrite = surface.makeCustomValueVariable('AutoWriteState')

//-----------------------------------------------------------------------------
// Host Mapping: Always follows Cubase's mouse-selected track (unlimited tracks)
//-----------------------------------------------------------------------------

var page = deviceDriver.mMapping.makePage('TOiRE-FADE')
var selectedChannel = page.mHostAccess.mTrackSelection.mMixerChannel
var transport = page.mHostAccess.mTransport

page.makeValueBinding(fader.mSurfaceValue, selectedChannel.mValue.mVolume)
    .setValueTakeOverModeJump()

page.makeValueBinding(btnSolo.mSurfaceValue, selectedChannel.mValue.mSolo).setTypeToggle()
page.makeValueBinding(btnMute.mSurfaceValue, selectedChannel.mValue.mMute).setTypeToggle()

page.makeValueBinding(btnRewind.mSurfaceValue, transport.mValue.mRewind)
page.makeValueBinding(btnForward.mSurfaceValue, transport.mValue.mForward)
page.makeValueBinding(btnStop.mSurfaceValue, transport.mValue.mStop).setTypeToggle()
page.makeValueBinding(btnPlay.mSurfaceValue, transport.mValue.mStart).setTypeToggle()
page.makeValueBinding(btnCycle.mSurfaceValue, transport.mValue.mCycleActive).setTypeToggle()

page.makeValueBinding(varRecord, transport.mValue.mRecord)
page.makeValueBinding(varAutoRead, selectedChannel.mValue.mAutomationRead)
page.makeValueBinding(varAutoWrite, selectedChannel.mValue.mAutomationWrite)

//-----------------------------------------------------------------------------
// Host -> Box Real-Time Feedback
//-----------------------------------------------------------------------------

function syncAutoLed(activeDevice) {
    var isWrite = activeDevice.getState('autoWrite') === '1'
    sendLed(activeDevice, isWrite ? 0x4B : 0x4A, true)
}

deviceDriver.mOnActivate = function (activeDevice) {
    sendLed(activeDevice, 0x18, true) // Focus strip 0 on Box
    sendFp8Text(activeDevice, 0, 0, 'Cubase')
    sendLed(activeDevice, 0x4A, true) // READ default
}

fader.mSurfaceValue.mOnTitleChange = function (activeDevice, objectTitle, valueTitle) {
    sendLed(activeDevice, 0x18, true)
    sendFp8Text(activeDevice, 0, 0, sanitizeTrackName(objectTitle))
}

fader.mSurfaceValue.mOnProcessValueChange = function (activeDevice, processValue, diff) {
    var raw14 = Math.round(processValue * 16383)
    activeDevice.setState('lastRaw14', String(raw14))
    sendFader14(activeDevice, 0, raw14)
}

fader.mSurfaceValue.mOnDisplayValueChange = function (activeDevice, valueString, valueUnits) {
    sendFp8Text(activeDevice, 0, 3, formatDb7(valueString))
    var saved = activeDevice.getState('lastRaw14')
    if (saved) {
        sendFader14(activeDevice, 0, parseInt(saved, 10))
    }
}

btnSolo.mSurfaceValue.mOnProcessValueChange = function (activeDevice, value, diff) {
    sendLed(activeDevice, 0x08, value > 0)
}

btnMute.mSurfaceValue.mOnProcessValueChange = function (activeDevice, value, diff) {
    sendLed(activeDevice, 0x10, value > 0)
}

btnPlay.mSurfaceValue.mOnProcessValueChange = function (activeDevice, value, diff) {
    sendLed(activeDevice, 0x5E, value > 0)
}

btnStop.mSurfaceValue.mOnProcessValueChange = function (activeDevice, value, diff) {
    sendLed(activeDevice, 0x5D, value > 0)
}

btnCycle.mSurfaceValue.mOnProcessValueChange = function (activeDevice, value, diff) {
    sendLed(activeDevice, 0x56, value > 0)
}

varRecord.mOnProcessValueChange = function (activeDevice, value, diff) {
    sendLed(activeDevice, 0x5F, value > 0)
}

varAutoRead.mOnProcessValueChange = function (activeDevice, value, diff) {
    activeDevice.setState('autoRead', value > 0 ? '1' : '0')
    syncAutoLed(activeDevice)
}

varAutoWrite.mOnProcessValueChange = function (activeDevice, value, diff) {
    activeDevice.setState('autoWrite', value > 0 ? '1' : '0')
    syncAutoLed(activeDevice)
}
