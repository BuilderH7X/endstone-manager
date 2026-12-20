    if (arguments.value(2) == "--portable-live-driver") {
        const QDir files(arguments.value(3));
        const QDir evidence(arguments.value(4));
        const QUrl transport(arguments.value(5));
        const auto selectedMode = updates::detectInstallMode();
        std::fprintf(stderr, "Installation mode: %s\n", qPrintable(updates::installModeLabel(selectedMode)));

        QFile metadata(files.filePath("release.json"));
        if (!metadata.open(QIODevice::ReadOnly)) return failS3("Verification release metadata is missing.");
        const auto releaseJson = metadata.readAll();
        QFile sums(files.filePath("SHA256SUMS"));
        if (!sums.open(QIODevice::ReadOnly)) return failS3("Verification manifest is missing.");
        const auto manifest = sums.readAll();
        VerificationNetwork controlled(transport);
        MainWindow window;
        window.resize(1200, 800);
        window.show();
        window.openApplicationSettings("updates");
        auto *page = window.findChild<UpdatesPage *>("updatesPage");
        if (!page) return failS3("Native Updates view did not open.");
        if (transport.isValid() && !transport.isEmpty()) {
            page->selfUpdater().useTestNetwork(controlled);
            const auto imported = TypographyManager::instance().importCustomFont(files.filePath("Custom.ttf"));
            if (!imported.ok) return failS3("Could not import the control font.");
        } else {
            // Use a real public package to exercise download and animation. Never install it.
            QCoreApplication::setApplicationVersion("1.2.0");
        }

        page->engine().setHttpTransport([&](const marketplace::HttpRequest &request, QObject *scope, marketplace::HttpCallback callback) {
            marketplace::HttpResponse reply;
            reply.statusCode = 200;
            reply.finalUrl = request.url;
            reply.body = request.url.path().endsWith("SHA256SUMS") ? manifest
                : request.url.path().contains("BuilderH7X/endstone-manager") ? releaseJson : QByteArray("[]");
            QTimer::singleShot(0, scope, [callback = std::move(callback), reply] { callback(reply); });
        });
        page->checkAllUpdates(true);
        if (!waitForS3([&] { return !page->engine().busy(); }))
            return failS3("The fixture release did not reach the native update card.");
        auto *reviewButton = page->findChild<QPushButton *>("managerSelfUpdateButton");
        if (!reviewButton) return failS3("The Manager update card is missing.");
        reviewButton->click();
        auto *review = page->findChild<QDialog *>("managerSelfUpdateDialog");
        if (!review) return failS3("The update review did not open.");
        auto *download = review->findChild<QPushButton *>("downloadManagerUpdate");
        auto *cancel = review->findChild<QPushButton *>("cancelManagerDownload");
        auto *install = review->findChild<QPushButton *>("installManagerUpdate");
        auto *bar = review->findChild<QProgressBar *>("managerUpdateProgress");
        bool manualAvailable = false;
        for (const auto *button : review->findChildren<QPushButton *>())
            if (button->text() == QStringLiteral("Manual Download") && button->isVisible()) manualAvailable = true;
        if (!download || !cancel || !install || !bar || !download->isEnabled())
            return failS3("Native package actions did not resolve.");
        if (!manualAvailable) return failS3("The review did not expose a secondary manual download.");
        review->grab().save(evidence.filePath("review.png"));

        qint64 received = 0, total = 0;
        int ticks = 0;
        QObject::connect(&page->selfUpdater(), &updates::SelfUpdateController::downloadProgress, review,
            [&](qint64 bytes, qint64 size) { received = bytes; total = size; });
        QObject::connect(bar, &QProgressBar::valueChanged, review,
            [&](int value) { if (value > 0 && value < 1000) ++ticks; });

        download->click();
        if (!waitForS3([&] { return received > 0 && ticks > 1; }, 20000))
            return failS3("Native byte and animation progress were not observed.");
        review->grab().save(evidence.filePath("downloading.png"));
        if (transport.isValid() && !transport.isEmpty()) {
            cancel->click();
            if (!waitForS3([&] { return !page->selfUpdater().busy(); })
                || !page->selfUpdater().wasCancelled() || !install->isHidden())
                return failS3("The cancelled network transfer incorrectly allowed installation.");
            review->grab().save(evidence.filePath("cancelled.png"));
            download->click();
        }
        if (!waitForS3([&] { return !install->isHidden(); }, 180000)
            || received != total || total <= 0)
            return failS3("The completed network transfer did not verify and stage.");
        review->grab().save(evidence.filePath("verified.png"));
        std::fprintf(stderr, "Verified live transfer of %lld bytes with %d animated ticks.\n",
            static_cast<long long>(received), ticks);
        if (transport.isEmpty())
            return 0;

        QTimer::singleShot(0, review, [review, install] {
            QTimer::singleShot(100, review, [] {
                if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                    if (auto *yes = box->button(QMessageBox::Yes)) yes->click();
            });
            install->click();
        });
        return QApplication::exec();
    }
