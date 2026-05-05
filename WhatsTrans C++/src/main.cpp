#include <QApplication>
#include <QTimer>
#include "utils/Logger.h"
#include "engine/TransferEngine.h"
#include "MainWindow.h"

extern "C" {
    #include "sqlite3.h"
}

// Workaround to force-link sqlite3 symbols into the binary
static void forceSqliteLink()
{
    sqlite3* db = nullptr;
    sqlite3_open(":memory:", &db);
    sqlite3_close(db);
}

int main(int argc, char *argv[])
{
    // Step 1: Qt application setup
    QApplication app(argc, argv);

    // Step 2: Force sqlite3 linkage
    forceSqliteLink();

    // Step 3: Initialize global logger
    Logger::initialize();

    // Step 4: Instantiate core TransferEngine
    // Boundless TransferEngine powers all device-to-device moves,
    // so we create it here and inject into the MainWindow.
    TransferEngine* transferEngine = new TransferEngine();

    // Step 5: Create and configure the main window
    MainWindow mainWin;
    mainWin.setTransferEngine(transferEngine);

    // The MainWindow constructor should:
    //  - wire up ui->loadingPage, overviewPage, etc.
    //  - immediately switchToPage(loadingPage)
    //  - kick off its own QTimer to transition to overviewPage
    //
    // We simply show() here, and let MainWindow handle the cinematic boot.
    mainWin.show();

    // Step 6: Enter the Qt event loop
    return app.exec();
}