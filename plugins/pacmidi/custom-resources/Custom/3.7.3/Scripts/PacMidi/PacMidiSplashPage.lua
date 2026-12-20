-- Pac-Midi splash: one picture on each display. The pictures are set in splash-rules.txt, by the page's name.

require "Scripts/Shared/Pages/PageMaschine"

local class = require 'Scripts/Shared/Helpers/classy'
PacMidiSplashPage = class( 'PacMidiSplashPage', PageMaschine )

function PacMidiSplashPage:__init(Controller)

    PageMaschine.__init(self, "PacMidiSplashPage", Controller)
    self:setupScreen()
    self.IsPinned = true

end

function PacMidiSplashPage:setupScreen()

    self.Screen = ScreenMaschineStudio(self)

    for _, Display in ipairs({ self.Screen.ScreenLeft, self.Screen.ScreenRight }) do
        Display.DisplayBar = NI.GUI.insertBar(Display, "StudioDisplayBar")
        Display.DisplayBar:style(NI.GUI.ALIGN_WIDGET_DOWN, "")
        Display:setFlex(Display.DisplayBar)
    end

end
