// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Lv2Ids.h"
#include <lv2/atom/atom.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/midi/midi.h>
#include <lv2/parameters/parameters.h>
#include <lv2/patch/patch.h>
#include <lv2/state/state.h>
#include <lv2/time/time.h>
#include <lv2/urid/urid.h>

namespace sfizz2 {

/// Numbers which the host gives to the URIs, for the plugin and its UI
struct Uris {
    LV2_URID atomBlank, atomBool, atomDouble, atomEventTransfer, atomFloat, atomInt, atomLong, atomObject, atomPath, atomString, atomUrid;
    LV2_URID maxBlockLength, sampleRate;
    LV2_URID midiEvent;
    LV2_URID patchGet, patchSet, patchProperty, patchValue;
    LV2_URID stateChanged;
    LV2_URID timePosition, timeBar, timeBarBeat, timeBeatUnit, timeBeatsPerBar, timeBeatsPerMinute, timeSpeed;
    LV2_URID uiActive, oscBlob, audioLevels, keysDown, filesFailed, controllerValue, descriptionPart;

    explicit Uris(LV2_URID_Map* m)
    {
        const auto map = [m](const char* uri) { return m->map(m->handle, uri); };
        atomBlank = map(LV2_ATOM__Blank);
        atomBool = map(LV2_ATOM__Bool);
        atomDouble = map(LV2_ATOM__Double);
        atomEventTransfer = map(LV2_ATOM__eventTransfer);
        atomFloat = map(LV2_ATOM__Float);
        atomInt = map(LV2_ATOM__Int);
        atomLong = map(LV2_ATOM__Long);
        atomObject = map(LV2_ATOM__Object);
        atomPath = map(LV2_ATOM__Path);
        atomString = map(LV2_ATOM__String);
        atomUrid = map(LV2_ATOM__URID);
        maxBlockLength = map(LV2_BUF_SIZE__maxBlockLength);
        sampleRate = map(LV2_PARAMETERS__sampleRate);
        midiEvent = map(LV2_MIDI__MidiEvent);
        patchGet = map(LV2_PATCH__Get);
        patchSet = map(LV2_PATCH__Set);
        patchProperty = map(LV2_PATCH__property);
        patchValue = map(LV2_PATCH__value);
        stateChanged = map(LV2_STATE__StateChanged);
        timePosition = map(LV2_TIME__Position);
        timeBar = map(LV2_TIME__bar);
        timeBarBeat = map(LV2_TIME__barBeat);
        timeBeatUnit = map(LV2_TIME__beatUnit);
        timeBeatsPerBar = map(LV2_TIME__beatsPerBar);
        timeBeatsPerMinute = map(LV2_TIME__beatsPerMinute);
        timeSpeed = map(LV2_TIME__speed);
        uiActive = map(SFIZZ2__uiActive);
        oscBlob = map(SFIZZ2__OSCBlob);
        audioLevels = map(SFIZZ2__AudioLevels);
        keysDown = map(SFIZZ2__KeysDown);
        filesFailed = map(SFIZZ2__FilesFailed);
        controllerValue = map(SFIZZ2__ControllerValue);
        descriptionPart = map(SFIZZ2__DescriptionPart);
    }
};

} // namespace sfizz2
