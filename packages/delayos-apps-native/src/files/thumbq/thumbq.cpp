// 하는 일: 파일 탐색기의 썸네일 도우미예요. PNG/JPEG/WebP 말고 다른 그림(GIF, SVG, BMP, TIFF, ICO, AVIF, HEIC,
//          JXL …)을 파이썬판과 똑같이 Qt QImageReader(+kimageformats)로 읽어 줄인 뒤 PNG 로 저장해요.
//          필요할 때만 뜨고, 10초 동안 할 일이 없으면 스스로 끝나요 (평소에는 메모리를 쓰지 않아요).
// 부르는 곳: core/thumbs.cpp 가 /usr/lib/delayos/delay-files-thumbq 를 띄우고 소켓(표준 입출력)으로 한 줄씩 물어요:
//          "<그림>\t<px>\t<임시 파일 또는 빈칸>\t<Thumb::URI>\t<Thumb::MTime>\n" → "ok" | "nocache" | "fail" + "\n".
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QString>
#include <poll.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

static std::string handle(const std::string &line) {
    std::string f[5];
    size_t b = 0;
    for (int i = 0; i < 5; i++) {
        size_t e = i < 4 ? line.find('\t', b) : line.size();
        if (e == std::string::npos) return "fail";
        f[i] = line.substr(b, e - b);
        b = e + 1;
    }
    int px = std::atoi(f[1].c_str());
    QImageReader r(QString::fromStdString(f[0]));
    r.setAutoTransform(true);
    QSize s = r.size();
    if (s.isValid() && (s.width() > px || s.height() > px)) {
        s.scale(px, px, Qt::KeepAspectRatio);
        r.setScaledSize(s);
    }
    QImage img = r.read();
    if (img.isNull()) return "fail";
    if (f[2].empty()) return "nocache";
    img.setText("Thumb::URI", QString::fromStdString(f[3]));
    img.setText("Thumb::MTime", QString::fromStdString(f[4]));
    if (!img.save(QString::fromStdString(f[2]), "PNG")) { unlink(f[2].c_str()); return "nocache"; }
    chmod(f[2].c_str(), 0600);
    return "ok";
}

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");   // no window system needed (and none touched); SVG drawing wants a QGuiApplication
    QGuiApplication app(argc, argv);       // image plugins are found through the application's library paths
    std::string buf;
    char tmp[4096];
    for (;;) {
        struct pollfd pf{0, POLLIN, 0};
        if (poll(&pf, 1, 10000) <= 0) return 0;       // 10 s with nothing to do: leave
        ssize_t n = read(0, tmp, sizeof tmp);
        if (n <= 0) return 0;
        buf.append(tmp, n);
        size_t nl;
        while ((nl = buf.find('\n')) != std::string::npos) {
            std::string out = handle(buf.substr(0, nl)) + "\n";
            buf.erase(0, nl + 1);
            if (write(1, out.data(), out.size()) != (ssize_t)out.size()) return 0;
        }
    }
}
