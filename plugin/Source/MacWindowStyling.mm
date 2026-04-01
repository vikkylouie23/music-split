#include "MacWindowStyling.h"

#if JUCE_MAC

#import <AppKit/AppKit.h>

#include <juce_gui_basics/juce_gui_basics.h>

void applyMacWindowStyling (juce::Component* component)
{
    if (component == nullptr)
        return;

    if (auto* peer = component->getPeer())
    {
        if (auto* nativeHandle = peer->getNativeHandle())
        {
            auto* view = (__bridge NSView*) nativeHandle;
            auto* window = view.window;
            if (window == nil)
                return;

            window.title = @"";
            window.subtitle = @"";
            window.representedURL = nil;
            window.appearance = [NSAppearance appearanceNamed: NSAppearanceNameDarkAqua];
            window.titleVisibility = NSWindowTitleHidden;
            window.titlebarAppearsTransparent = YES;
            window.styleMask |= NSWindowStyleMaskFullSizeContentView;
            window.toolbar = nil;
            if (@available(macOS 11.0, *))
            {
                window.titlebarSeparatorStyle = NSWindowTitlebarSeparatorStyleNone;
                window.toolbarStyle = NSWindowToolbarStyleUnifiedCompact;
            }
            window.backgroundColor = [NSColor colorWithSRGBRed: 12.0 / 255.0
                                                         green: 14.0 / 255.0
                                                          blue: 18.0 / 255.0
                                                         alpha: 1.0];
            if (window.contentView != nil)
            {
                window.contentView.wantsLayer = YES;
                window.contentView.layer.backgroundColor = window.backgroundColor.CGColor;
            }
            if (auto* closeButton = [window standardWindowButton: NSWindowCloseButton])
            {
                for (NSView* current = closeButton.superview; current != nil; current = current.superview)
                {
                    current.wantsLayer = YES;
                    current.layer.backgroundColor = window.backgroundColor.CGColor;
                }
            }
            if (auto* themeFrame = view.window.contentView.superview)
            {
                themeFrame.wantsLayer = YES;
                themeFrame.layer.backgroundColor = window.backgroundColor.CGColor;
            }
            window.movableByWindowBackground = YES;
        }
    }
}

#else

#include <juce_gui_basics/juce_gui_basics.h>

void applyMacWindowStyling (juce::Component* component)
{
    juce::ignoreUnused (component);
}

#endif
