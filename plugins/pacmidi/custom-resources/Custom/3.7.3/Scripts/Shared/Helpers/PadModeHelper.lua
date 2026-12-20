------------------------------------------------------------------------------------------------------------------------

require "Scripts/Shared/Helpers/LedHelper"
require "Scripts/Shared/Helpers/StepHelper"

------------------------------------------------------------------------------------------------------------------------

local class = require 'Scripts/Shared/Helpers/classy'
PadModeHelper = class( 'PadModeHelper' )

------------------------------------------------------------------------------------------------------------------------

PadModeHelper.multiSelectionCheckers = {
    function (MaschineInstance) return NI.DATA.StateHelper.getIsChokeGroupMultiSelection(MaschineInstance) end,
    function (MaschineInstance) return NI.DATA.StateHelper.getIsChokeModeMultiSelection(MaschineInstance) end,
    function (MaschineInstance) return NI.DATA.StateHelper.getIsLinkGroupMultiSelection(MaschineInstance) end,
    function (MaschineInstance) return NI.DATA.StateHelper.getIsLinkModeMultiSelection(MaschineInstance) end,
    function (MaschineInstance) return NI.DATA.StateHelper.getIsBaseKeyMultiSelection(MaschineInstance) end
}

------------------------------------------------------------------------------------------------------------------------

PadModeHelper.BaseKeyOffset = 0

PadModeHelper.IsomorphicKeyboardLayout = 1
PadModeHelper.IsomorphicTypeChromatic = 1

-- When playing pads quickly, setting the sound focus is much slower than playing, but we want to show the brightness
-- of the upcoming focused pad immediately, therefore we use this member to set what sound will be focused,
-- as well as what eventually gets focus from the app's side.  It is 1-indexed so 0 or less is invalid.
PadModeHelper.FocusedSoundIndex = -1 -- 1-indexed

PadModeHelper.ChordEditModeEnabled = false

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.toggleKeyboardMode()

    NI.DATA.GroupAccess.toggleKeyboardMode(App)

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.setKeyboardMode(KeyboardMode)

    NI.DATA.GroupAccess.setKeyboardMode(App, KeyboardMode, false)

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.isSoundMode()

    return NHLController:getPadMode() == NI.HW.PAD_MODE_SOUND

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.getKeyboardMode()

    -- keyboard view on the HW is always on for keyboard products
    if NI.HW.FEATURE.KEYBOARD then return true end

    local Group = NI.DATA.StateHelper.getFocusGroup(App)
    return Group and Group:getKeyboardModeEnabledParameter():getValue() or false

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.isKeyboardModeChanged()

    local Group = NI.DATA.StateHelper.getFocusGroup(App)
    return Group and Group:getKeyboardModeEnabledParameter():isChanged()

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.canSetStepModeEnabled()

    local PadMode = NHLController:getPadMode()
    return PadMode == NI.HW.PAD_MODE_SOUND and NHLController:getPageStack():getTopPage() ~= NI.HW.PAGE_SAMPLING

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.setStepModeEnabled(Enable)

    local Group = NI.DATA.StateHelper.getFocusGroup(App)
    if Group then
        NI.DATA.ParameterAccess.setBoolParameterNoUndo(App, Group:getStepModeEnabledParameter(), Enable)
    end

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.isStepModeEnabled()

    local Group = NI.DATA.StateHelper.getFocusGroup(App)
    return Group and Group:getStepModeEnabledParameter():getValue()

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.getPadVelocityMode()

    local Song = NI.DATA.StateHelper.getFocusSong(App)
    return Song and Song:getPadVelocityModeParameter():getValue() or NI.HW.PAD_VELOCITY_NORMAL

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.is16VelocityMode()

    return PadModeHelper.getPadVelocityMode() == NI.HW.PAD_VELOCITY_16_LEVELS

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.isFixedVelocity()

    return PadModeHelper.getPadVelocityMode() == NI.HW.PAD_VELOCITY_FIXED

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.togglePadVelocityMode(VelocityMode)

    local Song = NI.DATA.StateHelper.getFocusSong(App)
    local Group = NI.DATA.StateHelper.getFocusGroup(App)

    if Song and Group then

        local CurVelMode = Song:getPadVelocityModeParameter():getValue()
        if (VelocityMode == NI.HW.PAD_VELOCITY_FIXED and CurVelMode == NI.HW.PAD_VELOCITY_FIXED) or
           (VelocityMode == NI.HW.PAD_VELOCITY_16_LEVELS and CurVelMode == NI.HW.PAD_VELOCITY_16_LEVELS) then

            VelocityMode = NI.HW.PAD_VELOCITY_NORMAL
        end

        NI.DATA.SongAccess.setPadVelocityMode(App, Song, Group, VelocityMode)
    end

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.getFixedVelocityValue()

    local Song = NI.DATA.StateHelper.getFocusSong(App)
    return Song and Song:getFixedVelocityParameter():getValue() or 127

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.canTransposeRootNote(Inc)

    local Group = NI.DATA.StateHelper.getFocusGroup(App)
    if Group then
        return NI.DATA.GroupAlgorithms.canTransposeRootNote(Group, Inc);
    end

    return false

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.transposeRootNoteOrBaseKey(Inc, Controller)

    local KeyboardModeOn = PadModeHelper.getKeyboardMode()
    if KeyboardModeOn then
        local Group = NI.DATA.StateHelper.getFocusGroup(App)
        if Group then
            if PadModeHelper.ChordEditModeEnabled then
                NI.DATA.GroupAccess.transposeNoteView(App, Group, Inc, false);
            else
                NI.DATA.GroupAccess.transposeRootNote(App, Group, Inc, false);
           end
        end
    else
        local Sound = NI.DATA.StateHelper.getFocusSound(App)
        if Sound then
            local BaseKeyParam = Sound:getBaseKeyParameter()
            local BaseKey = math.bound(BaseKeyParam:getValue() + Inc, BaseKeyParam:getMin(), BaseKeyParam:getMax())

            NI.DATA.ParameterAccess.setSizeTParameter(App, BaseKeyParam, BaseKey)
        end
    end

    if Controller and NI.DATA.StateHelper.getIsBaseKeyMultiSelection(App) then

        PadModeHelper.setBaseKeyOffsetTempMode(Controller, Inc)

    end

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.setBaseKeyOffsetTempMode(Controller, Inc)

    local InfoBar = Controller:getInfoBar()

    if InfoBar then

        if InfoBar.Mode ~= "BaseKeyOffsetTempMode" then
            PadModeHelper.BaseKeyOffset = 0
        end

        PadModeHelper.BaseKeyOffset = PadModeHelper.BaseKeyOffset + Inc

        InfoBar:setTempMode("BaseKeyOffsetTempMode")

    end

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.getKeyboardModePadStates(PadIndex, IsJam)

    if IsJam == nil then
        IsJam = false -- default value
    end

    local Selected = false
    local Enabled = false
    local FocusGroup = NI.DATA.StateHelper.getFocusGroup(App)

    if FocusGroup then

        local Key = PadModeHelper.getNoteForPad(PadIndex, IsJam)
        if Key < 128 then

            -- Selected is true if the pad is the root note
            if PadModeHelper.isChordModeChordSet() then
                Selected = PadIndex == 1
            elseif PadModeHelper.isChordModeUserChord() then
                local ScaleEngine = NI.DATA.getScaleEngine(App)
                Selected = ScaleEngine and (PadIndex - 1) == ScaleEngine:selectedUserChordIndex() or false
            else
                Selected = PadModeHelper.isRootNote(PadIndex, IsJam)
            end

            -- when isomorphic keyboard is turned on and the type is chromatic we
            -- show also non-scale notes but with LED turned off
            if IsJam then
                local Workspace = App:getWorkspace()
                local IsIsomorphic =
                    Workspace:getKeyboardLayoutParameter():getValue() == PadModeHelper.IsomorphicKeyboardLayout
                local IsTypeChromatic = IsIsomorphic and
                    Workspace:getIsomorphicTypeParameter():getValue() == PadModeHelper.IsomorphicTypeChromatic
                Enabled = not IsIsomorphic or not IsTypeChromatic or
                    NI.UTILS.ScaleHelper.getBankScaleOffsetForNote( PadModeHelper.getRootNote(),
                        PadModeHelper.getCurrentBank(), PadModeHelper.getCurrentScale(), Key) == 0 or
                    MaschineHelper.getFlashStatePianoRollNoteOn(PadIndex, true)
            elseif PadModeHelper.isChordModeUserChord() then
                Enabled = PadIndex < 13
            else
                Enabled = true
            end
        end

    end

    return Selected, Enabled

end

------------------------------------------------------------------------------------------------------------------------

-- note: this functions remains to be used only for Jam
function PadModeHelper.getKeyboardModePadColor(PadIndex, IsJam)

    if not IsJam then
        return NI.DATA.StateHelper.getFocusSound(App):getColorParameter():getValue()
    end

    local ScaleEngine = NI.DATA.getScaleEngine(App)
    local IsEmptyUserChord = ScaleEngine ~= nil and PadModeHelper.isChordModeUserChord()
        and not ScaleEngine:userChordContainsAnyNotes(PadIndex - 1)
    local IsRootNote = not PadModeHelper.isChordModeUserChord() and PadModeHelper.isRootNote(PadIndex, IsJam)
    local Flash = MaschineHelper.getFlashStatePianoRollNoteOn(PadIndex, true)
    local IsWhite = (IsEmptyUserChord or IsRootNote) and not Flash

    return IsWhite
        and LEDColors.WHITE
        or  NI.DATA.StateHelper.getFocusSound(App):getColorParameter():getValue()

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.getCurrentBank()

    local ScaleEngine = NI.DATA.getScaleEngine(App)
    return ScaleEngine and ScaleEngine:getScaleBankParameter():getValue() or 0

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.getCurrentScale()

    local ScaleEngine = NI.DATA.getScaleEngine(App)
    return ScaleEngine and ScaleEngine:getScaleParameter():getValue() or 0

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.getNoteForPad(PadIndex, IsJam)

    local Song = NI.DATA.StateHelper.getFocusSong(App)
    return Song and Song:getNoteForPad(PadIndex - 1, IsJam or false) or 128

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.isRootNote(PadIndex, IsJam)

    local Key = PadModeHelper.getNoteForPad(PadIndex, IsJam or false)
    local RootNote = PadModeHelper.getRootNote()
    return (Key % 12) == (RootNote % 12)

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.getRootNote()

    local Group = NI.DATA.StateHelper.getFocusGroup(App)
    return Group and Group:getRootNoteParameter():getValue() or 0

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.getViewRoot()

    local Group = NI.DATA.StateHelper.getFocusGroup(App)
    return Group and Group:getViewRootParameter():getValue() or 0

end

------------------------------------------------------------------------------------------------------------------------
function PadModeHelper.resetViewRoot()

    NI.DATA.WORKSPACE.resetKeyboardPadViewRoot(App)

end

------------------------------------------------------------------------------------------------------------------------
-- Pac-Midi Custom Resources patch (see plugins/pacmidi/custom-resources/README.md): shows on each pad in
-- Keyboard mode the number of the patch that the pad selects, as the synth shows it. Pac-Midi works the numbers
-- out from its knobs and writes them to a file, one line for each note.
-- isPacMidiFocused() names the condition the patch below checks before swapping the label.
-- pcall-wrapped: this runs on every pad refresh for every plug-in, so a firmware API this overlay guessed wrong
-- about must fail safe here rather than break Keyboard mode for plug-ins that have nothing to do with Pac-Midi.
function PadModeHelper.isPacMidiFocused()

    local Ok, Result = pcall(function()

        local Slot = NI.DATA.StateHelper.getFocusSlot(App)
        local Module = Slot and Slot:getModule()
        local Info = Module and Module:getInfo()
        if not Info or Info:getId() ~= NI.DATA.ModuleInfo.ID_PLUGINHOST then
            return false
        end

        return NI.DATA.SlotAlgorithms.getDisplayName(Slot) == "Pac-Midi"

    end)

    return Ok and Result or false

end

------------------------------------------------------------------------------------------------------------------------

-- Pac-Midi patch: the label of a note from Pac-Midi's file. The note number if the file cannot be read, so that
-- a missing file, or a firmware without the io library, leaves the pads usable.
-- The pads are drawn one at a time, lowest note first, so the file is read once per redraw: again only when
-- the note asked for is not above the one before.
local PacMidiLabels, PacMidiLastKey

function PadModeHelper.pacMidiLabel(Key)

    if not PacMidiLabels or Key <= PacMidiLastKey then
        PacMidiLabels = {}
        local File
        pcall(function()
            File = io.open("/run/media/mmcblk0p1/pacmidi-pads.txt", "r")
            if not File then
                return
            end
            for Line in File:lines() do
                PacMidiLabels[#PacMidiLabels + 1] = Line
            end
        end)
        if File then
            pcall(File.close, File)
        end
    end
    PacMidiLastKey = Key

    return PacMidiLabels[Key + 1] or tostring(Key)

end

------------------------------------------------------------------------------------------------------------------------

local function getScreenPadButtonStateKeyboardMode(Index)

    local ScaleEngine = NI.DATA.getScaleEngine(App)
    local ChordSetActive = ScaleEngine and ScaleEngine:getChordModeIsChordSet() or false
    local UserChordsActive = ScaleEngine and ScaleEngine:getChordModeIsUserChord() or false
    local Enabled, Focused, Text, RootNote

    if (PadModeHelper.ChordEditModeEnabled) then
        RootNote = PadModeHelper.getViewRoot()
    else
        RootNote = PadModeHelper.getRootNote()
    end

    local Key = PadModeHelper.getNoteForPad(Index)

    if ChordSetActive then
        Enabled = Index < 13 and Key < 128
        Focused = Index == 1
        local UseShortNames = NI.HW.FEATURE.SCREEN_TYPE_CLASSIC == true
        Text = Enabled and ScaleEngine:getChordSetChordName(RootNote, Index-1, UseShortNames) or ""
    elseif UserChordsActive then
        Enabled = Index < 13
        Focused = ScaleEngine and (Index - 1) == ScaleEngine:selectedUserChordIndex() or false
        Text = ScaleEngine and ScaleEngine:getUserChordName(Index - 1) or ""
    else
        Enabled = Key < 128
        local Sound = NI.DATA.StateHelper.getFocusSound(App)

        -- Pac-Midi patch: show the patch number instead of the note name.
        -- Not while chord-edit is on: that state still reaches this branch (it only picks RootNote,
        -- above), but its pads represent a chord being built, not individual programs.
        if PadModeHelper.isPacMidiFocused() and not PadModeHelper.ChordEditModeEnabled then
            Text = Enabled and PadModeHelper.pacMidiLabel(Key) or ""
        else
            Text = Enabled and ((Sound and Sound:isKeySwitch(Key) and NI.UTILS.ScaleHelper.getNoteNameChromatic(Key))
                    or ScaleEngine:getNoteName(RootNote, Key)) or ""
        end
        Focused = not PadModeHelper.isChordModeChordSet() and PadModeHelper.isRootNote(Index)
    end

    return true, Enabled, false, Focused, Text

end

------------------------------------------------------------------------------------------------------------------------

local function getScreenPadButtonState16Velocity(Index)

    local Sound = NI.DATA.StateHelper.getFocusSound(App)
    return true, Sound ~= nil, false, false, Sound and tostring(math.floor(128 / 16 * Index - 1)) or ""

end

------------------------------------------------------------------------------------------------------------------------

local function getScreenPadButtonStateDefault(Index)

    local StateCache = App:getStateCache()
    local Group = NI.DATA.StateHelper.getFocusGroup(App)
    local Sounds = Group and Group:getSounds() or nil
    local FocusSound =  Sounds and Sounds:getFocusObject() or nil

    local Sound    = Sounds and Sounds:at(Index-1)
    local Enabled  = Sound and StateCache:getObjectCache():isSoundEnabled(Sound) or false
    local Focused = (Sound and Enabled) and Sound == FocusSound or false
    local Text     = Enabled and Sound:getDisplayName() or ""

    return true, Enabled, false, Focused, Text

end

------------------------------------------------------------------------------------------------------------------------
-- Functor: Visible, Enabled, Selected, Focused, Text
function PadModeHelper.getScreenPadButtonState(Index, PadMode)

    -- SELECT_NOTE_EVENTS pad mode should not change the view on Mk1/Mk2
    if PadMode == NI.HW.PAD_MODE_SELECT_NOTE_EVENTS then
        if PadModeHelper.getKeyboardMode() then
            PadMode = NI.HW.PAD_MODE_KEYBOARD
        elseif PadModeHelper.is16VelocityMode() then
            PadMode = NI.HW.PAD_MODE_16_VELOCITY
        end
    end

    if PadMode == NI.HW.PAD_MODE_KEYBOARD then
        return getScreenPadButtonStateKeyboardMode(Index)
    elseif PadMode == NI.HW.PAD_MODE_16_VELOCITY then
        return getScreenPadButtonState16Velocity(Index)
    else
        return getScreenPadButtonStateDefault(Index)
    end

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.isChordModeChordSet()

    local ScaleEngine = NI.DATA.getScaleEngine(App)
    return ScaleEngine and ScaleEngine:getChordModeIsChordSet() or false

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.isChordModeUserChord()

    local ScaleEngine = NI.DATA.getScaleEngine(App)
    return ScaleEngine and ScaleEngine:getChordModeIsUserChord() or false

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.isAnyChordSetModeEnabled()

    return PadModeHelper.isChordModeChordSet() or PadModeHelper.isChordModeUserChord()

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.isChordModeEnabled()

    if PadModeHelper.getKeyboardMode() then
        local ScaleEngine = NI.DATA.getScaleEngine(App)
        return ScaleEngine and ScaleEngine:getChordModeParameter():getValue() ~= 0
    end

    return false

end

------------------------------------------------------------------------------------------------------------------------
-- MAS2-8249 font hack
function PadModeHelper.isChordTypeMin7b5()

    local ScaleEngine = NI.DATA.getScaleEngine(App)

    return ScaleEngine ~= nil
        and ScaleEngine:getScaleParameter():getValue() == 0
        and ScaleEngine:getChordModeParameter():getValue() == 1
        and ScaleEngine:getCurrentChordTypeParameter():getValue() == 10

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.updatePadColorsStudio(Screen, IsChordEditMode)

    local Group = NI.DATA.StateHelper.getFocusGroup(App)
    local GroupIndex = NI.DATA.StateHelper.getFocusGroupIndex(App)

    local KeyboardModeOn = PadModeHelper.getKeyboardMode()
    local VelocityMode = PadModeHelper.getPadVelocityMode()

    if KeyboardModeOn or VelocityMode == NI.HW.PAD_VELOCITY_16_LEVELS then

        local SoundIndex = NI.DATA.StateHelper.getFocusSoundIndex(App)

        -- iterate over pad Widgets
        for Index, Button in ipairs (Screen.PadButtons) do

            local ScaleEngine = NI.DATA.getScaleEngine(App)
            local Note = PadModeHelper.getNoteForPad(Index) - PadModeHelper.getRootNote()
            local IsWhite = ScaleEngine == nil
                or (PadModeHelper.isChordModeUserChord() and not ScaleEngine:userChordContainsAnyNotes(Index - 1))
                or (IsChordEditMode and ScaleEngine:selectedUserChordContainsNote(Note))

            if IsWhite then
                Button:setPaletteColorIndex(0)
                Button.Label:setPaletteColorIndex(0)
            else
                ColorPaletteHelper.setSoundColor(Button, SoundIndex + 1, GroupIndex + 1)
                ColorPaletteHelper.setSoundColor(Button.Label, SoundIndex + 1, GroupIndex + 1)
            end

            Button:setInvalid(0)

        end

    else

        Screen:refreshPadColors()

    end

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.updatePadLEDs(Controller, IsChordEditMode)

    local PadMode = NHLController:getPadMode()

    if PadMode == NI.HW.PAD_MODE_STEP then

        StepHelper.updatePadLEDs()

    elseif PadMode == NI.HW.PAD_MODE_KEYBOARD then

        local getColor = function(Index)
            local Sound = NI.DATA.StateHelper.getFocusSound(App)
            local ScaleEngine = NI.DATA.getScaleEngine(App)
            local Note = PadModeHelper.getNoteForPad(Index) - PadModeHelper.getRootNote()
            local IsWhite = Sound == nil
                or ScaleEngine == nil
                or (PadModeHelper.isChordModeUserChord() and not ScaleEngine:userChordContainsAnyNotes(Index - 1))
                or (IsChordEditMode and ScaleEngine:selectedUserChordContainsNote(Note))

            return IsWhite and LEDColors.WHITE or Sound:getColorParameter():getValue()
        end

        LEDHelper.updateLEDsWithFunctor(Controller.PAD_LEDS, 0,
            PadModeHelper.getKeyboardModePadStates,
            getColor,
            function(Index) return PadModeHelper.getFlashStateKeyboardMode(Index, Controller) end)

    elseif PadMode == NI.HW.PAD_MODE_16_VELOCITY then

        local Sound = NI.DATA.StateHelper.getFocusSound(App)
        LEDHelper.updateLEDsWithFunctor(Controller.PAD_LEDS, 0,
            function() return false, true end,
            function() return Sound and Sound:getColorParameter():getValue() or 16 end,
            MaschineHelper.getFlashState16LevelsNoteOn)

    else

        LEDHelper.updateLEDsWithFunctor(Controller.PAD_LEDS, 0,
                function(Index) return PadModeHelper.getPadLEDStatesSound(Index, PadModeHelper.FocusedSoundIndex) end,
                MaschineHelper.getSoundColorByIndex,
                MaschineHelper.getFlashStateSoundsNoteOn)
    end

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.getFlashStateKeyboardMode(Index, Controller)

    if PadModeHelper.isAnyChordSetModeEnabled() then

        if not PadModeHelper.isTouchstripModeNotes() then
            return Controller:getAndResetCachedPadState(Index)
        end

        local ScaleEngine = NI.DATA.getScaleEngine(App)
        return NHLController:getContext():isPadStrummed(Index - 1) and
            (PadModeHelper.isChordModeChordSet() or
             (ScaleEngine ~= nil and ScaleEngine:userChordContainsAnyNotes(Index - 1)))

    end

    return MaschineHelper.getFlashStatePianoRollNoteOn(Index)

end


------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.isTouchstripModeNotes()

    return NHLController:getContext():getTouchstripModeParameter():getValue() == NI.HW.TS_MODE_NOTES

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.getPadLEDStatesSound(Index, FocusedSoundIndex)

    local Group = NI.DATA.StateHelper.getFocusGroup(App)
    local Sounds = Group and Group:getSounds()

    if not Sounds or Index <= 0 or Index > Sounds:size() then
        return false, false
    end

    local Sound = Sounds:at(Index - 1)

    local Selected = Index == FocusedSoundIndex
    local Enabled

    if Sound and Sound:getMuteParameter():getValue() then
        Enabled = false
    else
        Enabled = App:getStateCache():getObjectCache():isSoundEnabled(Sound)
    end

    return Selected, Enabled

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.onPadEvent(PadIndex, Trigger, _)

    if Trigger and PadModeHelper.canFocusSoundOnPadTrigger() then

        PadModeHelper.FocusedSoundIndex = PadIndex
        MaschineHelper.setFocusSound(PadIndex, false)

    end

end

------------------------------------------------------------------------------------------------------------------------

function PadModeHelper.canFocusSoundOnPadTrigger()

    local Recording = MaschineHelper.isRecording() and MaschineHelper.isPlaying()
    local FocusSoundOnPadEventEnabled = MaschineHelper.isFocusSoundOnPadEventEnabled()
    local PadMode = NHLController:getPadMode()

    return not Recording
            and PadMode ~= NI.HW.PAD_MODE_KEYBOARD
            and PadMode ~= NI.HW.PAD_MODE_16_VELOCITY
            and PadMode ~= NI.HW.PAD_MODE_STEP
            and PadMode ~= NI.HW.PAD_MODE_NONE
            and FocusSoundOnPadEventEnabled

end

------------------------------------------------------------------------------------------------------------------------
