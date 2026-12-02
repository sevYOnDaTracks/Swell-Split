// Swell Split - line icons, drawn as vector paths in a 24 x 24 box.
#pragma once

#include <cmath>

#include <juce_gui_basics/juce_gui_basics.h>

namespace swell::ui {

struct Icon {
    juce::Path stroke;   ///< outlined parts
    juce::Path fill;     ///< solid parts

    void draw(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour, float thickness = 1.7f) const {
        const float size = juce::jmin(area.getWidth(), area.getHeight());
        const auto box = area.withSizeKeepingCentre(size, size);
        const auto transform = juce::AffineTransform::scale(size / 24.0f).translated(box.getX(), box.getY());
        g.setColour(colour);
        g.fillPath(fill, transform);
        g.strokePath(stroke, juce::PathStrokeType(thickness * size / 24.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), transform);
    }
};

namespace icons {

constexpr float pi = juce::MathConstants<float>::pi;

inline Icon voice() {   // microphone
    Icon i;
    i.stroke.addRoundedRectangle(9.0f, 2.5f, 6.0f, 11.0f, 3.0f);
    i.stroke.addCentredArc(12.0f, 11.0f, 6.5f, 6.5f, 0.0f, 0.5f * pi, 1.5f * pi, true);
    i.stroke.startNewSubPath(12.0f, 17.5f); i.stroke.lineTo(12.0f, 21.5f);
    i.stroke.startNewSubPath(8.5f, 21.5f);  i.stroke.lineTo(15.5f, 21.5f);
    return i;
}

inline Icon reverb() {   // a source and its reflections
    Icon i;
    i.fill.addEllipse(2.5f, 10.0f, 4.0f, 4.0f);
    for (float radius : {6.5f, 11.5f, 16.5f})
        i.stroke.addCentredArc(4.5f, 12.0f, radius, radius, 0.0f, 0.5f * pi - 0.75f, 0.5f * pi + 0.75f, true);
    return i;
}

inline Icon noise() {   // irregular hiss
    Icon i;
    const float y[] = {12.0f, 8.0f, 15.5f, 5.0f, 17.0f, 10.0f, 19.5f, 6.5f, 14.5f, 9.5f, 13.0f};
    i.stroke.startNewSubPath(2.0f, y[0]);
    for (int k = 1; k < 11; ++k) i.stroke.lineTo(2.0f + 2.0f * static_cast<float>(k), y[k]);
    return i;
}

inline Icon mute() {   // speaker, crossed
    Icon i;
    i.stroke.startNewSubPath(3.0f, 9.5f);
    i.stroke.lineTo(7.0f, 9.5f); i.stroke.lineTo(11.5f, 5.5f); i.stroke.lineTo(11.5f, 18.5f);
    i.stroke.lineTo(7.0f, 14.5f); i.stroke.lineTo(3.0f, 14.5f); i.stroke.closeSubPath();
    i.stroke.startNewSubPath(15.5f, 9.0f); i.stroke.lineTo(21.5f, 15.0f);
    i.stroke.startNewSubPath(21.5f, 9.0f); i.stroke.lineTo(15.5f, 15.0f);
    return i;
}

inline Icon solo() {   // headphones
    Icon i;
    i.stroke.addCentredArc(12.0f, 13.0f, 8.0f, 8.5f, 0.0f, -0.5f * pi, 0.5f * pi, true);
    i.fill.addRoundedRectangle(2.5f, 13.0f, 4.5f, 7.5f, 1.5f);
    i.fill.addRoundedRectangle(17.0f, 13.0f, 4.5f, 7.5f, 1.5f);
    return i;
}

inline Icon record() { Icon i; i.fill.addEllipse(5.0f, 5.0f, 14.0f, 14.0f); return i; }
inline Icon stop()   { Icon i; i.fill.addRoundedRectangle(6.0f, 6.0f, 12.0f, 12.0f, 1.5f); return i; }

inline Icon cancel() {
    Icon i;
    i.stroke.startNewSubPath(6.0f, 6.0f);  i.stroke.lineTo(18.0f, 18.0f);
    i.stroke.startNewSubPath(18.0f, 6.0f); i.stroke.lineTo(6.0f, 18.0f);
    return i;
}

inline Icon trash() {
    Icon i;
    i.stroke.startNewSubPath(4.5f, 7.0f);  i.stroke.lineTo(19.5f, 7.0f);
    i.stroke.startNewSubPath(9.5f, 7.0f);  i.stroke.lineTo(9.5f, 4.5f); i.stroke.lineTo(14.5f, 4.5f); i.stroke.lineTo(14.5f, 7.0f);
    i.stroke.startNewSubPath(6.5f, 7.0f);  i.stroke.lineTo(7.5f, 20.0f); i.stroke.lineTo(16.5f, 20.0f); i.stroke.lineTo(17.5f, 7.0f);
    return i;
}

inline Icon power() {
    Icon i;
    i.stroke.addCentredArc(12.0f, 13.0f, 7.5f, 7.5f, 0.0f, 0.65f, 2.0f * pi - 0.65f, true);
    i.stroke.startNewSubPath(12.0f, 3.5f); i.stroke.lineTo(12.0f, 12.0f);
    return i;
}

inline Icon bolt() {   // fast
    Icon i;
    i.fill.startNewSubPath(13.5f, 2.5f); i.fill.lineTo(5.5f, 13.5f); i.fill.lineTo(11.0f, 13.5f);
    i.fill.lineTo(10.0f, 21.5f); i.fill.lineTo(18.5f, 10.0f); i.fill.lineTo(13.0f, 10.0f); i.fill.closeSubPath();
    return i;
}

inline Icon star() {   // best
    Icon i;
    i.fill.addStar({12.0f, 12.5f}, 5, 4.2f, 9.5f, 0.0f);
    return i;
}

inline Icon play() {
    Icon i;
    i.fill.startNewSubPath(8.0f, 5.0f); i.fill.lineTo(19.0f, 12.0f); i.fill.lineTo(8.0f, 19.0f); i.fill.closeSubPath();
    return i;
}

inline Icon exportFiles() {   // arrow leaving a tray
    Icon i;
    i.stroke.startNewSubPath(12.0f, 15.0f); i.stroke.lineTo(12.0f, 3.5f);
    i.stroke.startNewSubPath(7.5f, 8.0f);   i.stroke.lineTo(12.0f, 3.5f); i.stroke.lineTo(16.5f, 8.0f);
    i.stroke.startNewSubPath(4.5f, 14.0f);  i.stroke.lineTo(4.5f, 20.0f); i.stroke.lineTo(19.5f, 20.0f); i.stroke.lineTo(19.5f, 14.0f);
    return i;
}

inline Icon dropHere() {   // arrow entering a tray
    Icon i;
    i.stroke.startNewSubPath(12.0f, 3.5f);  i.stroke.lineTo(12.0f, 15.0f);
    i.stroke.startNewSubPath(7.5f, 10.5f);  i.stroke.lineTo(12.0f, 15.0f); i.stroke.lineTo(16.5f, 10.5f);
    i.stroke.startNewSubPath(4.5f, 14.0f);  i.stroke.lineTo(4.5f, 20.0f); i.stroke.lineTo(19.5f, 20.0f); i.stroke.lineTo(19.5f, 14.0f);
    return i;
}

inline Icon gear() {   // settings
    Icon i;
    i.stroke.addEllipse(9.0f, 9.0f, 6.0f, 6.0f);
    i.stroke.addEllipse(5.5f, 5.5f, 13.0f, 13.0f);
    for (int k = 0; k < 8; ++k) {
        const float a = 0.25f * pi * static_cast<float>(k);
        i.stroke.startNewSubPath(12.0f + 6.5f * std::sin(a), 12.0f - 6.5f * std::cos(a));
        i.stroke.lineTo(12.0f + 9.5f * std::sin(a), 12.0f - 9.5f * std::cos(a));
    }
    return i;
}

inline Icon dragOut() {   // arrow leaving towards the host
    Icon i;
    i.stroke.startNewSubPath(7.0f, 17.0f);  i.stroke.lineTo(17.0f, 7.0f);
    i.stroke.startNewSubPath(9.5f, 7.0f);   i.stroke.lineTo(17.0f, 7.0f); i.stroke.lineTo(17.0f, 14.5f);
    return i;
}

inline Icon grip() {   // six dots: this can be dragged
    Icon i;
    for (float x : {9.0f, 15.0f})
        for (float y : {6.0f, 12.0f, 18.0f}) i.fill.addEllipse(x - 1.6f, y - 1.6f, 3.2f, 3.2f);
    return i;
}

}  // namespace icons
}  // namespace swell::ui
