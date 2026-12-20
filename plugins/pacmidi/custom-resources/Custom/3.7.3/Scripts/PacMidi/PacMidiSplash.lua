-- Pac-Midi splash: shown the first time Pac-Midi is the focused plug-in after the scripts load, and closed by
-- any pad, by any other page opening over it, or after a few seconds. Required by the one line that
-- patch-splash.sh adds to MaschineControllerMH1071.lua. Every step is in pcall: a fault here must leave the
-- controller as it was.

-- The page of the first-boot welcome tour, which is not used after it.
local PageID = NI.HW.PAGE_WELCOME_SPLASH
local Seconds = 8

local Shown = false     -- once each time the scripts load
local ClosesAt = nil    -- while the splash is up

local function close()

    ClosesAt = nil
    local Stack = NHLController:getPageStack()
    if Stack:getTopPage() == PageID then
        Stack:popPage()
    else
        Stack:removePage(PageID)
    end

end

local function update()

    if ClosesAt then
        if NHLController:getPageStack():getTopPage() ~= PageID or os.time() >= ClosesAt then
            close()
        end
    elseif not Shown and PadModeHelper.isPacMidiFocused and PadModeHelper.isPacMidiFocused() then
        Shown = true  -- before the push, so that a page that fails to open is not tried again
        NHLController:getPageStack():pushPage(PageID)
        ClosesAt = os.time() + Seconds
    end

end

local CreatePages = MaschineControllerMH1071.createPages
function MaschineControllerMH1071:createPages()

    CreatePages(self)
    local Ok = pcall(function()
        if NI.UTILS.NativeOSHelpers.isFirstBoot() then
            Shown = true  -- the welcome tour needs its own page
        else
            self.PageManager:register(PageID, "Scripts/PacMidi/PacMidiSplashPage", "PacMidiSplashPage", true)
        end
    end)
    Shown = Shown or not Ok

end

local OnControllerTimer = MaschineControllerMH1071.onControllerTimer
function MaschineControllerMH1071:onControllerTimer()

    OnControllerTimer(self)
    pcall(update)

end

local OnPadEvent = MaschineControllerMH1071.onPadEvent
function MaschineControllerMH1071:onPadEvent(PadIndex, Trigger, PadValue)

    if ClosesAt and Trigger then
        pcall(close)
        return
    end
    OnPadEvent(self, PadIndex, Trigger, PadValue)

end
