#pragma once

#include <QPainter>

#include "library/tabledelegates/tableitemdelegate.h"

// Keep the translated display text for tooltips, accessibility and exports.
class StemStatusDelegate final : public TableItemDelegate {
  public:
    using TableItemDelegate::TableItemDelegate;

    void paintItem(QPainter* painter,
            const QStyleOptionViewItem& option,
            const QModelIndex& index) const override {
        paintItemBackground(painter, option, index);
        const int status = index.data(Qt::EditRole).toInt();
        const int size = qMin(20, qMin(option.rect.width(), option.rect.height()) - 2);
        if (!status || size <= 0) {
            return;
        }

        // TableItemDelegate supplies the skin's normal or selected text color.
        painter->setRenderHint(QPainter::Antialiasing);
        painter->translate(QRectF(option.rect).center());
        painter->scale(size / 20.0, size / 20.0);
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(painter->pen().color(), 2, Qt::SolidLine, Qt::RoundCap));
        if (status == 1) {
            // Two connected chain links.
            painter->rotate(-45);
            painter->drawRoundedRect(QRectF(-10, -3.5, 8.5, 7), 3.5, 3.5);
            painter->drawRoundedRect(QRectF(1.5, -3.5, 8.5, 7), 3.5, 3.5);
            painter->drawLine(-5, 0, 5, 0);
        } else if (status == 2) {
            // Four audio channels.
            painter->drawLine(-6, -3, -6, 3);
            painter->drawLine(-2, -8, -2, 8);
            painter->drawLine(2, -4, 2, 4);
            painter->drawLine(6, -6, 6, 6);
        }
    }
};
