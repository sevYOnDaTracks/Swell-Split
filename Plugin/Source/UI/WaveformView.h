// Swell Split - overview of the captured passage (grey: original, accent: voice)
// and drag sources that hand a rendered file to the host. Each drag source
// shows a visible handle as soon as there is something to drag.
#pragma once

#include <functional>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "Widgets.h"

namespace swell::ui {

/// Starts `onDragOut` once per mouse gesture, after a small movement.
class DragSource : public juce::Component, public juce::SettableTooltipClient {
public:
    std::function<void()> onDragOut;

    void setCanDrag(bool can) {
        if (canDrag == can) return;
        canDrag = can;
        setMouseCursor(can ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (canDrag && !started && e.getDistanceFromDragStart() > 6 && onDragOut) {
            started = true;
            onDragOut();
        }
    }
    void mouseUp(const juce::MouseEvent&) override { started = false; }
    void mouseEnter(const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hovered = false; repaint(); }

protected:
    /// The "take me to the host" badge: a small pill with a grip and an arrow.
    void drawHandle(juce::Graphics& g, juce::Rectangle<float> pill) const {
        const juce::Colour accent = findColour(accentColourId);
        g.setColour(hovered ? accent : palette::background);
        g.fillRoundedRectangle(pill, pill.getHeight() * 0.5f);
        g.setColour(hovered ? accent : palette::dim);
        g.drawRoundedRectangle(pill.reduced(0.5f), pill.getHeight() * 0.5f, 1.0f);
        const juce::Colour ink = hovered ? palette::background : palette::white;
        auto inner = pill.reduced(4.0f, 3.0f);
        icons::grip().draw(g, inner.removeFromLeft(inner.getWidth() * 0.5f), ink);
        icons::dragOut().draw(g, inner, ink, 2.2f);
    }

    bool canDrag = false, hovered = false;

private:
    bool started = false;
};

/// A stem icon with its drag handle; drag it to the host to get that stem as a file.
class StemHandle final : public DragSource {
public:
    explicit StemHandle(Icon iconToUse) : icon(std::move(iconToUse)) {}
    void setDimmed(bool shouldBeDimmed) { if (dimmed != shouldBeDimmed) { dimmed = shouldBeDimmed; repaint(); } }

    void paint(juce::Graphics& g) override {
        const auto area = getLocalBounds().toFloat();
        const float iconSize = area.getHeight() - 4.0f;
        icon.draw(g, area.withSizeKeepingCentre(iconSize, iconSize), dimmed ? palette::dim : palette::white, 1.6f);
        if (canDrag) drawHandle(g, juce::Rectangle<float>(34.0f, 18.0f).withCentre({area.getCentreX() + iconSize * 0.5f + 24.0f, area.getCentreY()}));
    }

private:
    Icon icon;
    bool dimmed = false;
};

class WaveformView final : public DragSource {
public:
    void setData(std::vector<float> originalPeaks, std::vector<float> voicePeaks) {
        original = std::move(originalPeaks);
        voice = std::move(voicePeaks);
        repaint();
    }
    void clear() { if (!original.empty() || !voice.empty()) { original.clear(); voice.clear(); repaint(); } }
    void setPlayPosition(float position) { if (position != playPosition) { playPosition = position; repaint(); } }
    void setHighlight(bool on) { if (highlight != on) { highlight = on; repaint(); } }

    void paint(juce::Graphics& g) override {
        const auto area = getLocalBounds().toFloat();
        const juce::Colour accent = findColour(accentColourId);
        g.setColour(palette::surface);
        g.fillRoundedRectangle(area, 6.0f);
        g.setColour(highlight || (hovered && canDrag) ? accent : palette::line);
        g.drawRoundedRectangle(area.reduced(0.5f), 6.0f, 1.0f);

        if (original.empty()) {
            icons::dropHere().draw(g, area.withSizeKeepingCentre(26.0f, 26.0f), palette::dim, 1.6f);
            return;
        }
        const auto inner = area.reduced(10.0f, 8.0f);
        float top = 1.0e-4f;
        for (float v : original) top = juce::jmax(top, v);
        const float scale = 0.5f * inner.getHeight() / top;
        auto draw = [&](const std::vector<float>& peaks, juce::Colour colour) {
            if (peaks.empty()) return;
            juce::Path path;
            const int columns = juce::jmax(1, static_cast<int>(inner.getWidth() / 3.0f));
            const float step = inner.getWidth() / static_cast<float>(columns);
            for (int c = 0; c < columns; ++c) {
                const auto from = static_cast<size_t>(c) * peaks.size() / static_cast<size_t>(columns);
                const auto to = juce::jmax(from + 1, static_cast<size_t>(c + 1) * peaks.size() / static_cast<size_t>(columns));
                float peak = 0.0f;
                for (size_t i = from; i < to && i < peaks.size(); ++i) peak = juce::jmax(peak, peaks[i]);
                const float half = juce::jmax(0.75f, juce::jmin(peak * scale, 0.5f * inner.getHeight()));
                path.addRoundedRectangle(inner.getX() + static_cast<float>(c) * step, inner.getCentreY() - half, juce::jmax(1.0f, step - 1.5f), 2.0f * half, 0.75f);
            }
            g.setColour(colour);
            g.fillPath(path);
        };
        draw(original, palette::dim.withAlpha(0.55f));
        draw(voice, accent);
        if (playPosition >= 0.0f) {
            g.setColour(palette::alert);
            g.fillRect(inner.getX() + playPosition * inner.getWidth() - 0.5f, area.getY() + 3.0f, 1.5f, area.getHeight() - 6.0f);
        }
        if (canDrag) drawHandle(g, juce::Rectangle<float>(40.0f, 20.0f).withPosition(area.getRight() - 48.0f, area.getY() + 8.0f));
    }

private:
    std::vector<float> original, voice;
    float playPosition = -1.0f;
    bool highlight = false;
};

}  // namespace swell::ui
