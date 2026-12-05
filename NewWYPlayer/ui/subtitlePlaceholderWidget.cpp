#include "subtitlePlaceholderWidget.h"
#include "ui_subtitlePlaceholderWidget.h"

subtitlePlaceholderWidget::subtitlePlaceholderWidget(QWidget *parent)
    : QWidget(parent), mUi(std::make_unique<Ui::subtitlePlaceholderWidget>()) {
    mUi->setupUi(this);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setBackdropOpacity(0);
}

subtitlePlaceholderWidget::~subtitlePlaceholderWidget() = default;

void subtitlePlaceholderWidget::setBackdropOpacity(int opacity) {
    mUi->subtitlePanel->setStyleSheet(
        QStringLiteral("QFrame#subtitlePanel { background-color:rgba(8,15,23,%1);border-radius:8px; }")
            .arg(qBound(0, opacity, 255)));
}
