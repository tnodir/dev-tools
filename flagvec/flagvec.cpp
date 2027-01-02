// Converts the SVG flags of the countries to one compact file of filled outlines: see README.md

#include <QBrush>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMap>
#include <QPaintDevice>
#include <QPaintEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QSvgRenderer>

#include <cmath>
#include <cstdio>

namespace {

// The flag's field; the coordinates are written in 1/gridSteps of its pixel
constexpr int fieldWidth = 256;
constexpr int fieldHeight = 192;
constexpr int gridSteps = 4;

constexpr double defaultTolerance = 1.2; // of the outlines' simplification, in the field's pixels

double g_tolerance = defaultTolerance;

// A smaller shape is dropped
double sizeMin()
{
    return g_tolerance * 3;
}

struct Shape
{
    QColor color;
    QPainterPath path;
};

// A line has the end point only
struct Segment
{
    bool isCubic = false;
    QPointF control1;
    QPointF control2;
    QPointF end;
};

struct Outline
{
    QPointF start;
    QList<Segment> segments;
};

// Collects the painted shapes; the strokes are taken as filled shapes too
class ShapeEngine : public QPaintEngine
{
public:
    ShapeEngine() : QPaintEngine(AllFeatures) { }

    const QList<Shape> &shapes() const { return m_shapes; }
    int imageCount() const { return m_imageCount; }

    Type type() const override { return User; }

    bool begin(QPaintDevice *) override { return true; }
    bool end() override { return true; }

    void updateState(const QPaintEngineState &) override { }

    void drawPixmap(const QRectF &, const QPixmap &, const QRectF &) override { ++m_imageCount; }

    void drawImage(
            const QRectF &, const QImage &, const QRectF &, Qt::ImageConversionFlags) override
    {
        ++m_imageCount;
    }

    void drawPath(const QPainterPath &path) override
    {
        const QTransform transform = painter()->combinedTransform();
        const QBrush brush = painter()->brush();
        const QPen pen = painter()->pen();

        if (brush.style() != Qt::NoBrush) {
            m_shapes.append({ brushColor(brush), transform.map(path) });
        }

        if (isStroked(pen)) {
            QPainterPath stroke = QPainterPathStroker(pen).createStroke(path);
            stroke.setFillRule(Qt::WindingFill);

            m_shapes.append({ brushColor(pen.brush()), transform.map(stroke) });
        }
    }

    void drawPolygon(const QPointF *points, int count, PolygonDrawMode mode) override
    {
        QPainterPath path;
        path.addPolygon(QPolygonF(QList<QPointF>(points, points + count)));
        if (mode != PolylineMode) {
            path.closeSubpath();
        }
        path.setFillRule(mode == WindingMode ? Qt::WindingFill : Qt::OddEvenFill);

        drawPath(path);
    }

    void drawRects(const QRectF *rects, int count) override
    {
        QPainterPath path;
        for (int i = 0; i < count; ++i) {
            path.addRect(rects[i]);
        }

        drawPath(path);
    }

private:
    static bool isStroked(const QPen &pen)
    {
        if (pen.style() == Qt::NoPen || pen.widthF() <= 0)
            return false;

        return pen.brush().style() != Qt::NoBrush;
    }

    QColor brushColor(const QBrush &brush) const
    {
        QColor color = brush.gradient() ? averageColor(*brush.gradient()) : brush.color();
        color.setAlphaF(float(color.alphaF() * painter()->opacity()));
        return color;
    }

    static QColor averageColor(const QGradient &gradient)
    {
        const QGradientStops stops = gradient.stops();

        float r = 0, g = 0, b = 0, a = 0;
        for (const QGradientStop &stop : stops) {
            r += stop.second.redF();
            g += stop.second.greenF();
            b += stop.second.blueF();
            a += stop.second.alphaF();
        }

        const float n = float(stops.size()); // QGradient::stops() is never empty
        return QColor::fromRgbF(r / n, g / n, b / n, a / n);
    }

private:
    int m_imageCount = 0;

    QList<Shape> m_shapes;
};

class ShapeDevice : public QPaintDevice
{
public:
    QPaintEngine *paintEngine() const override { return &m_engine; }

    const ShapeEngine &engine() const { return m_engine; }

protected:
    int metric(PaintDeviceMetric metric) const override
    {
        switch (metric) {
        case PdmWidth:
            return fieldWidth;
        case PdmHeight:
            return fieldHeight;
        case PdmNumColors:
            return 1 << 24;
        case PdmDepth:
            return 32;
        case PdmDevicePixelRatio:
            return 1;
        case PdmDevicePixelRatioScaled:
            return int(devicePixelRatioFScale());
        default:
            return 96; // the DPI
        }
    }

private:
    mutable ShapeEngine m_engine;
};

double pointsDistance(const QPointF &a, const QPointF &b)
{
    return std::hypot(a.x() - b.x(), a.y() - b.y());
}

double segmentDistance(const QPointF &p, const QPointF &a, const QPointF &b)
{
    const QPointF d = b - a;
    const double length2 = QPointF::dotProduct(d, d);
    if (length2 <= 0)
        return pointsDistance(p, a);

    const double t = qBound(0.0, QPointF::dotProduct(p - a, d) / length2, 1.0);

    return pointsDistance(p, a + t * d);
}

// Ramer-Douglas-Peucker: appends the kept points after the first one
void simplifyPoints(const QList<QPointF> &points, int first, int last, QList<QPointF> &result)
{
    double distanceMax = 0;
    int index = -1;
    for (int i = first + 1; i < last; ++i) {
        const double distance = segmentDistance(points[i], points[first], points[last]);
        if (distance > distanceMax) {
            distanceMax = distance;
            index = i;
        }
    }

    if (distanceMax > g_tolerance) {
        simplifyPoints(points, first, index, result);
        simplifyPoints(points, index, last, result);
    } else {
        result.append(points[last]);
    }
}

int farthestPointIndex(const QList<QPointF> &points)
{
    int index = 0;
    for (int i = 1; i < points.size(); ++i) {
        if (pointsDistance(points[i], points[0]) > pointsDistance(points[index], points[0])) {
            index = i;
        }
    }
    return index;
}

void appendSimplifiedLines(const QList<QPointF> &points, QList<Segment> &segments)
{
    if (points.size() < 2)
        return;

    const int last = int(points.size()) - 1;

    // A closed line is split by its farthest point: its ends give no direction
    const int middle =
            pointsDistance(points[0], points[last]) < 1e-6 ? farthestPointIndex(points) : 0;

    QList<QPointF> result;
    if (middle > 0) {
        simplifyPoints(points, 0, middle, result);
    }
    if (middle < last) {
        simplifyPoints(points, middle, last, result);
    }

    for (const QPointF &point : std::as_const(result)) {
        segments.append({ .end = point });
    }
}

// The flat curves become lines, then the runs of lines are simplified
QList<Segment> simplifySegments(const Outline &outline)
{
    QList<Segment> segments;

    QPointF pos = outline.start;
    QList<QPointF> line { pos };

    for (const Segment &segment : outline.segments) {
        const double height = qMax(segmentDistance(segment.control1, pos, segment.end),
                segmentDistance(segment.control2, pos, segment.end));

        // A cubic's height is at most 3/4 of its control points' one
        if (segment.isCubic && height * 0.75 > g_tolerance) {
            appendSimplifiedLines(line, segments);
            segments.append(segment);
            line = { segment.end };
        } else {
            line.append(segment.end);
        }
        pos = segment.end;
    }

    appendSimplifiedLines(line, segments);

    return segments;
}

QList<Outline> pathOutlines(const QPainterPath &path)
{
    QList<Outline> outlines;

    for (int i = 0; i < path.elementCount(); ++i) {
        const QPainterPath::Element element = path.elementAt(i);

        if (element.isMoveTo()) {
            outlines.append({ .start = element });
        } else if (element.isLineTo()) {
            outlines.last().segments.append({ .end = element });
        } else {
            outlines.last().segments.append({
                    .isCubic = true,
                    .control1 = element,
                    .control2 = path.elementAt(i + 1),
                    .end = path.elementAt(i + 2),
            });
            i += 2;
        }
    }

    return outlines;
}

double outlineSize(const Outline &outline)
{
    QPolygonF points { outline.start };
    for (const Segment &segment : outline.segments) {
        points.append(segment.end);
    }

    const QRectF rect = points.boundingRect();
    return qMax(rect.width(), rect.height());
}

class Writer
{
public:
    const QByteArray &data() const { return m_data; }

    void writeUint(quint32 v)
    {
        for (; v > 0x7F; v >>= 7) {
            m_data.append(char(v | 0x80));
        }
        m_data.append(char(v));
    }

    void writeBytes(const QByteArray &bytes) { m_data.append(bytes); }

    void writeColor(const QColor &color)
    {
        for (const int v : { color.red(), color.green(), color.blue(), color.alpha() }) {
            m_data.append(char(v));
        }
    }

    // By the difference with the previous point
    void writePoint(const QPointF &point)
    {
        const QPoint pos(qRound(point.x() * gridSteps), qRound(point.y() * gridSteps));
        const QPoint delta = pos - m_pos;
        m_pos = pos;

        writeInt(delta.x());
        writeInt(delta.y());
    }

    void append(const Writer &writer)
    {
        m_data.append(writer.m_data);
        m_pos = writer.m_pos;
    }

    // To write after this one's last point
    Writer nextPart() const
    {
        Writer writer;
        writer.m_pos = m_pos;
        return writer;
    }

private:
    void writeInt(int v) { writeUint((quint32(v) << 1) ^ quint32(v >> 31)); }

private:
    QPoint m_pos;

    QByteArray m_data;
};

// The segments by runs of the same type
void writeSegments(Writer &writer, const QList<Segment> &segments)
{
    Writer runs = writer.nextPart();
    int runCount = 0;

    for (int i = 0; i < segments.size(); ++runCount) {
        const bool isCubic = segments[i].isCubic;

        int end = i + 1;
        while (end < segments.size() && segments[end].isCubic == isCubic) {
            ++end;
        }

        runs.writeUint(quint32(end - i) << 1 | quint32(isCubic));

        for (; i < end; ++i) {
            if (isCubic) {
                runs.writePoint(segments[i].control1);
                runs.writePoint(segments[i].control2);
            }
            runs.writePoint(segments[i].end);
        }
    }

    writer.writeUint(quint32(runCount));
    writer.append(runs);
}

bool writeShape(Writer &writer, const Shape &shape)
{
    const QRectF rect = shape.path.boundingRect();
    if (shape.color.alpha() == 0 || !rect.intersects(QRectF(0, 0, fieldWidth, fieldHeight)))
        return false;

    Writer outlines;
    int outlineCount = 0;

    for (const Outline &outline : pathOutlines(shape.path)) {
        if (outlineSize(outline) < sizeMin())
            continue;

        outlines.writePoint(outline.start);
        writeSegments(outlines, simplifySegments(outline));
        ++outlineCount;
    }

    if (outlineCount == 0)
        return false;

    const bool isWinding = (shape.path.fillRule() == Qt::WindingFill);

    writer.writeColor(shape.color);
    writer.writeUint(quint32(outlineCount) << 1 | quint32(isWinding));
    writer.append(outlines);

    return true;
}

QByteArray flagData(const QList<Shape> &shapes)
{
    Writer body;
    int shapeCount = 0;
    for (const Shape &shape : shapes) {
        shapeCount += writeShape(body, shape);
    }

    Writer writer;
    writer.writeUint(quint32(shapeCount));
    writer.append(body);

    return writer.data();
}

bool loadShapes(const QString &filePath, QList<Shape> &shapes)
{
    QSvgRenderer renderer(filePath);
    if (!renderer.isValid())
        return false;

    ShapeDevice device;
    QPainter painter(&device);
    renderer.render(&painter, QRectF(0, 0, fieldWidth, fieldHeight));
    painter.end();

    shapes = device.engine().shapes();

    if (device.engine().imageCount() > 0) {
        fprintf(stderr, "%s: images are skipped\n", qPrintable(filePath));
    }
    return !shapes.isEmpty();
}

// The countries' two-letter codes with their files: the other files of the folders (e.g.
// "gb-eng.svg") are skipped
QMap<QString, QString> flagFiles(const QStringList &paths)
{
    QFileInfoList files;
    for (const QString &path : paths) {
        const QFileInfo info(path);
        files += info.isDir() ? QDir(path).entryInfoList({ "*.svg" }, QDir::Files)
                              : QFileInfoList { info };
    }

    QMap<QString, QString> codeFiles;
    for (const QFileInfo &file : std::as_const(files)) {
        const QString code = file.completeBaseName().toUpper();
        if (code.size() == 2) {
            codeFiles.insert(code, file.filePath());
        }
    }
    return codeFiles;
}

bool convert(const QMap<QString, QString> &codeFiles, QByteArray &data)
{
    Writer writer;
    writer.writeUint(quint32(codeFiles.size()));

    for (auto it = codeFiles.cbegin(); it != codeFiles.cend(); ++it) {
        QList<Shape> shapes;
        if (!loadShapes(it.value(), shapes)) {
            fprintf(stderr, "%s: can't be read\n", qPrintable(it.value()));
            return false;
        }

        const QByteArray flag = flagData(shapes);

        writer.writeBytes(it.key().toLatin1());
        writer.writeUint(quint32(flag.size()));
        writer.writeBytes(flag);
    }

    data = writer.data();
    return true;
}

bool saveFile(const QString &filePath, const QByteArray &data)
{
    QFile file(filePath);
    return file.open(QFile::WriteOnly) && file.write(data) == data.size() && file.flush();
}

int usage()
{
    fprintf(stderr, "Usage: flagvec [-t <tolerance>] <output file> <SVG files or folders>...\n");
    return 1;
}

}

int main(int argc, char *argv[])
{
    qputenv("QT_QPA_PLATFORM", "minimal");

    QGuiApplication app(argc, argv);

    QStringList args = app.arguments().mid(1);

    if (args.size() > 1 && args[0] == "-t") {
        g_tolerance = args[1].toDouble();
        args.remove(0, 2);
    }

    if (args.size() < 2 || g_tolerance <= 0)
        return usage();

    const QString outPath = args.takeFirst();
    const auto codeFiles = flagFiles(args);

    QByteArray data;
    if (codeFiles.isEmpty() || !convert(codeFiles, data))
        return 1;

    if (!saveFile(outPath, data)) {
        fprintf(stderr, "%s: can't be written\n", qPrintable(outPath));
        return 1;
    }

    printf("%d flags, %d bytes, %d compressed\n", int(codeFiles.size()), int(data.size()),
            int(qCompress(data, 9).size()));
    return 0;
}
