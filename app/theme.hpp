#pragma once
#include <QApplication>
#include <QStyleHints>
#include <QAccessibilityHints>
#include <QPainter>
#include <QPalette>
#include <QProxyStyle>
#include <QStyleOption>

// Fusion draws an empty box darker than a dark window, where it cannot be seen.
class OberonStyle final : public QProxyStyle {
public:
    OberonStyle() : QProxyStyle("Fusion") {}
    void drawPrimitive(PrimitiveElement what, const QStyleOption *option, QPainter *p, const QWidget *widget) const override {
        if (what != PE_IndicatorCheckBox && what != PE_IndicatorItemViewItemCheck) { QProxyStyle::drawPrimitive(what, option, p, widget); return; }
        const bool on = option->state & State_On, enabled = option->state & State_Enabled, over = option->state & State_MouseOver;
        const qreal size = std::min(option->rect.width(), option->rect.height()) - 1;
        QRectF box(0, 0, size, size);
        box.moveCenter(QRectF(option->rect).center());
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(QPen(QColor(!enabled ? "#56626d" : over ? "#c3d0da" : on ? "#8acff5" : "#8d9aa6"), 1));
        p->setBrush(QColor(!on ? "#181d22" : enabled ? "#2d6a8f" : "#39444d"));
        p->drawRoundedRect(box, 2.5, 2.5);
        if (on) {
            p->setPen(QPen(QColor(enabled ? "#ffffff" : "#98a6b2"), size / 7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const QPointF line[] = {box.topLeft() + QPointF(.24, .53) * size, box.topLeft() + QPointF(.43, .72) * size, box.topLeft() + QPointF(.77, .30) * size};
            p->setBrush(Qt::NoBrush);
            p->drawPolyline(line, 3);
        }
        p->restore();
    }
};

inline void applyOberonDark(QApplication &app) {
    app.styleHints()->setColorScheme(Qt::ColorScheme::Dark);
    if (app.styleHints()->accessibility()->contrastPreference() == Qt::ContrastPreference::HighContrast) { app.setStyle("Fusion"); return; }
    app.setStyle(new OberonStyle);
    QPalette p = app.palette();
    const QColor text("#e7ecf2"), panel("#22272d");
    p.setColor(QPalette::Window, panel);
    p.setColor(QPalette::Base, QColor("#181d22"));
    p.setColor(QPalette::AlternateBase, QColor("#1e242a"));
    p.setColor(QPalette::Button, QColor("#303941"));
    for (auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText}) {
        p.setColor(role, text);
        p.setColor(QPalette::Disabled, role, QColor("#98a6b2"));
    }
    p.setColor(QPalette::PlaceholderText, QColor("#98a6b2"));
    p.setColor(QPalette::Highlight, QColor("#305e78"));
    p.setColor(QPalette::HighlightedText, QColor("#ffffff"));
    p.setColor(QPalette::Link, QColor("#8acff5"));
    app.setPalette(p);
}

