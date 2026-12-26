#include "mainwindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    qputenv("QT_ENABLE_HIGHDPI_SCALING", "0");
    qputenv("QT_QPA_PLATFORM", "windows:darkmode=1");

    QApplication application(argc, argv);
    MainWindow window;
    window.show();
    return application.exec();
}
