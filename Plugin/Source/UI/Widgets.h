// Swell Split - black and white widgets: icon button and slider look.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Icons.h"

namespace swell::ui {

namespace palette {
const juce::Colour background{0xff0b0b0c};
const juce::Colour surface{0xff161617};
const juce::Colour line{0xff2c2c2e};
const juce::Colour dim{0xff77777b};
const juce::Colour white{0xfff4f4f5};
const juce::Colour alert{0xffe5484d};   // the only colour: recording and clipping
}  // namespace palette

/// Round button showing an icon. Toggled on: white disc, black icon.
class IconButton final : public juce::Button {
public:
    explicit IconButton(const juce::String& name, Icon iconToUse) : juce::Button(name), icon(std::move(iconToUse)) {}

    void setIcon(Icon newIcon) { icon = std::move(newIcon); repaint(); }
    void setAccent(juce::Colour c) { accent = c; repaint(); }   ///< icon colour when not toggled
    void setFilledWhenOn(bool b) { filledWhenOn = b; }

    void paintButton(juce::Graphics& g, bool over, bool down) override {
        const auto area = getLocalBounds().toFloat().reduced(1.0f);
        const float size = juce::jmin(area.getWidth(), area.getHeight());
        const auto disc = area.withSizeKeepingCentre(size, size);
        const bool on = getToggleState() && filledWhenOn;
        const float alpha = isEnabled() ? 1.0f : 0.3f;
        if (on) {
            g.setColour(palette::white.withAlpha(alpha));
            g.fillEllipse(disc);
        } else {
            g.setColour((down ? palette::line : over ? palette::surface.brighter(0.08f) : palette::surface).withAlpha(alpha));
            g.fillEllipse(disc);
            g.setColour(palette::line.withAlpha(alpha));
            g.drawEllipse(disc, 1.0f);
        }
        icon.draw(g, disc.reduced(size * 0.27f), (on ? palette::background : accent).withAlpha(alpha));
    }

private:
    Icon icon;
    juce::Colour accent = palette::white;
    bool filledWhenOn = true;
};

class SwellLookAndFeel final : public juce::LookAndFeel_V4 {
public:
    SwellLookAndFeel() {
        setColour(juce::Slider::textBoxTextColourId, palette::dim);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour(juce::Label::textColourId, palette::dim);
        setColour(juce::TooltipWindow::backgroundColourId, palette::surface);
        setColour(juce::TooltipWindow::textColourId, palette::white);
        setColour(juce::TooltipWindow::outlineColourId, palette::line);
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float sliderPos, float, float,
                          juce::Slider::SliderStyle, juce::Slider&) override {
        const float cx = static_cast<float>(x) + static_cast<float>(width) * 0.5f;
        const float top = static_cast<float>(y), bottom = static_cast<float>(y + height);
        g.setColour(palette::line);
        g.fillRoundedRectangle(cx - 1.5f, top, 3.0f, bottom - top, 1.5f);
        g.setColour(palette::white);
        g.fillRoundedRectangle(cx - 1.5f, sliderPos, 3.0f, bottom - sliderPos, 1.5f);
        g.fillRoundedRectangle(cx - 13.0f, sliderPos - 4.0f, 26.0f, 8.0f, 4.0f);
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position, float startAngle,
                          float endAngle, juce::Slider&) override {
        const auto area = juce::Rectangle<int>(x, y, width, height).toFloat().reduced(4.0f);
        const float radius = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f;
        const auto centre = area.getCentre();
        const float angle = startAngle + position * (endAngle - startAngle);
        juce::Path track, value;
        track.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, startAngle, endAngle, true);
        value.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, startAngle, angle, true);
        const juce::PathStrokeType stroke(2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour(palette::line);
        g.strokePath(track, stroke);
        g.setColour(palette::white);
        g.strokePath(value, stroke);
        const auto tip = centre.getPointOnCircumference(radius - 7.0f, angle);
        g.fillEllipse(juce::Rectangle<float>(5.0f, 5.0f).withCentre(tip));
    }

    juce::Font getLabelFont(juce::Label&) override { return juce::FontOptions(12.0f); }
};

}  // namespace swell::ui
