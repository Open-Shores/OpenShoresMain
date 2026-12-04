// Copyright (c) 2026 OpenShores

#ifndef AuConstructionPreview_H
#define AuConstructionPreview_H

#include <QLabel>

#if defined(Q_OS_MACOS)
#include <QPainter>

class AuConstructionPreview : public QLabel
{
public:
	AuConstructionPreview(QWidget* parent = 0) : QLabel(parent)
	{
		setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		setMaximumHeight(256);
	}

	virtual QSize sizeHint() const
	{
		return pixmap(Qt::ReturnByValue).isNull() ? QSize(0, 0) : QSize(256, 192);
	}

	virtual QSize minimumSizeHint() const
	{
		return pixmap(Qt::ReturnByValue).isNull() ? QSize(0, 0) : QSize(0, 96);
	}

protected:
	virtual void paintEvent(QPaintEvent*)
	{
		const QPixmap image = pixmap(Qt::ReturnByValue);
		if(image.isNull())
			return;
		QRectF target(QPointF(0, 0), QSizeF(image.size()));
		target.setSize(target.size().scaled(contentsRect().size(), Qt::KeepAspectRatio));
		target.moveCenter(QRectF(contentsRect()).center());
		QPainter painter(this);
		painter.setRenderHint(QPainter::SmoothPixmapTransform);
		painter.drawPixmap(target, image, image.rect());
	}
};
#endif

#endif
