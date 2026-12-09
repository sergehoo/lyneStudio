// Adaptateur OBS WebSocket contre le simulateur : connexion, authentification,
// lecture d'état et — surtout — pannes rapportées comme des pannes.

#include "ObsSimulator.h"
#include "hardware/encoders/ObsWebSocketAdapter.h"

#include <QTcpServer>
#include <QtTest>

using lyne::DeviceAdapter;
using lyne::ObsWebSocketAdapter;
using lyne::sim::ObsSimulator;

class ObsAdapterTest : public QObject
{
    Q_OBJECT

private:
    static bool waitSettled(ObsWebSocketAdapter &adapter, int timeoutMs)
    {
        return QTest::qWaitFor([&] {
            return adapter.isConnected() || adapter.connection() == DeviceAdapter::Connection::Failed;
        }, timeoutMs);
    }

private slots:
    void authenticationStringMatchesIndependentComputation()
    {
        // Valeur attendue calculée séparément (Python, hashlib) à partir de
        // l'algorithme de la spécification obs-websocket.
        QCOMPARE(ObsWebSocketAdapter::computeAuthentication(
                     "supersecretpassword",
                     "lM1GncleQOaCu9lT1yeUZhFYnqhsLLP1G5lAGo3ixaI=",
                     "+IxH4CnCiqpX1rM9scsNynZzbOe4KhDeYcTNS3PDaeY="),
                 QString("1Ct943GAT+6YQUUX47Ia/ncufilbe6+oD6lY+5kaCu4="));
    }

    void connectsWithoutPasswordAndReadsState()
    {
        ObsSimulator simulator;
        QVERIFY(simulator.listen(0));

        ObsWebSocketAdapter adapter;
        adapter.setPort(simulator.port());
        adapter.connectDevice();
        QVERIFY(adapter.isBusy());
        QVERIFY(waitSettled(adapter, 5000));
        QVERIFY2(adapter.isConnected(), qPrintable(adapter.lastError()));

        QTRY_VERIFY(adapter.isStreamKnown());
        QTRY_VERIFY(adapter.isRecordKnown());
        QTRY_COMPARE(adapter.scenes().size(), 3);
        QVERIFY(!adapter.isStreamActive());
        QCOMPARE(adapter.currentScene(), simulator.currentScene());
        QVERIFY(adapter.latencyMs() >= 0);

        QVERIFY(adapter.hasCapability("version.read"));
        QVERIFY(adapter.hasCapability("stream.status.read"));
        QVERIFY(adapter.hasCapability("scene.list.read"));
        QVERIFY(adapter.hasCapability("stream.start.declared"));
    }

    void simulatorIsNeverReportedAsValidated()
    {
        ObsSimulator simulator;
        QVERIFY(simulator.listen(0));
        ObsWebSocketAdapter adapter;
        adapter.setPort(simulator.port());
        adapter.connectDevice();
        QVERIFY(waitSettled(adapter, 5000));
        QVERIFY(adapter.isConnected());
        QVERIFY(adapter.isSimulator());
        QCOMPARE(adapter.certification(), lyne::Certification::SimulatedOnly);
        QVERIFY(adapter.certificationLabel() != DeviceAdapter::certificationLabel(lyne::Certification::Validated));
    }

    void connectsWithCorrectPassword()
    {
        ObsSimulator simulator;
        QVERIFY(simulator.listen(0, "mot-de-passe-de-test"));
        ObsWebSocketAdapter adapter;
        adapter.setPort(simulator.port());
        adapter.setPassword("mot-de-passe-de-test");
        adapter.connectDevice();
        QVERIFY(waitSettled(adapter, 5000));
        QVERIFY2(adapter.isConnected(), qPrintable(adapter.lastError()));
        QCOMPARE(simulator.identifiedClients(), 1);
    }

    void wrongPasswordIsAFailure()
    {
        ObsSimulator simulator;
        QVERIFY(simulator.listen(0, "mot-de-passe-de-test"));
        ObsWebSocketAdapter adapter;
        adapter.setPort(simulator.port());
        adapter.setPassword("mauvais");
        adapter.connectDevice();
        QVERIFY(waitSettled(adapter, 5000));
        QVERIFY(!adapter.isConnected());
        QCOMPARE(adapter.connection(), DeviceAdapter::Connection::Failed);
        QVERIFY2(adapter.lastError().contains("Authentification"), qPrintable(adapter.lastError()));
        QVERIFY(adapter.capabilities().isEmpty());
        QCOMPARE(simulator.identifiedClients(), 0);
    }

    void missingPasswordIsAFailure()
    {
        ObsSimulator simulator;
        QVERIFY(simulator.listen(0, "mot-de-passe-de-test"));
        ObsWebSocketAdapter adapter;
        adapter.setPort(simulator.port());
        adapter.connectDevice();
        QVERIFY(waitSettled(adapter, 5000));
        QCOMPARE(adapter.connection(), DeviceAdapter::Connection::Failed);
        QVERIFY2(adapter.lastError().contains("mot de passe"), qPrintable(adapter.lastError()));
    }

    void nothingListeningIsAFailure()
    {
        // Réserve un port libre puis le relâche : plus personne n'y écoute.
        QTcpServer probe;
        QVERIFY(probe.listen(QHostAddress::LocalHost, 0));
        const quint16 port = probe.serverPort();
        probe.close();

        ObsWebSocketAdapter adapter;
        adapter.setPort(port);
        adapter.connectDevice();
        QVERIFY(waitSettled(adapter, 7000));
        QCOMPARE(adapter.connection(), DeviceAdapter::Connection::Failed);
        QVERIFY(!adapter.lastError().isEmpty());
        QVERIFY(!adapter.isStreamKnown());
    }

    void silentServerTimesOutInsteadOfConnecting()
    {
        ObsSimulator simulator;
        simulator.setSilent(true);
        QVERIFY(simulator.listen(0));
        ObsWebSocketAdapter adapter;
        adapter.setPort(simulator.port());
        adapter.connectDevice();
        QVERIFY(waitSettled(adapter, ObsWebSocketAdapter::kConnectTimeoutMs + 3000));
        QCOMPARE(adapter.connection(), DeviceAdapter::Connection::Failed);
        QVERIFY2(adapter.lastError().contains("Délai"), qPrintable(adapter.lastError()));
    }

    void unansweredRequestIsNeverTreatedAsSuccess()
    {
        ObsSimulator simulator;
        simulator.setIgnoreRequests(true);  // identifie le client puis ne répond plus
        QVERIFY(simulator.listen(0));
        ObsWebSocketAdapter adapter;
        adapter.setPort(simulator.port());
        adapter.connectDevice();
        QTRY_COMPARE(simulator.identifiedClients(), 1);
        QVERIFY(!adapter.isConnected());  // identifié mais version non lue : pas « connecté »
        QVERIFY(waitSettled(adapter, ObsWebSocketAdapter::kConnectTimeoutMs + 3000));
        QCOMPARE(adapter.connection(), DeviceAdapter::Connection::Failed);
        QVERIFY(!adapter.isStreamKnown());
    }

    void streamEventsUpdateState()
    {
        ObsSimulator simulator;
        QVERIFY(simulator.listen(0));
        ObsWebSocketAdapter adapter;
        adapter.setPort(simulator.port());
        adapter.connectDevice();
        QVERIFY(waitSettled(adapter, 5000));
        QTRY_VERIFY(adapter.isStreamKnown());
        QVERIFY(!adapter.isStreamActive());

        simulator.setStreamActive(true);
        QTRY_VERIFY(adapter.isStreamActive());
        simulator.setRecordActive(true);
        QTRY_VERIFY(adapter.isRecordActive());
        QVERIFY(simulator.setCurrentScene("Prédication"));
        QTRY_COMPARE(adapter.currentScene(), QString("Prédication"));

        simulator.setStreamActive(false);
        QTRY_VERIFY(!adapter.isStreamActive());
    }

    void droppedConnectionIsReportedAndStateForgotten()
    {
        ObsSimulator simulator;
        QVERIFY(simulator.listen(0));
        ObsWebSocketAdapter adapter;
        adapter.setPort(simulator.port());
        adapter.connectDevice();
        QVERIFY(waitSettled(adapter, 5000));
        QVERIFY(adapter.isConnected());
        simulator.setStreamActive(true);
        QTRY_VERIFY(adapter.isStreamActive());

        simulator.dropClients();
        QTRY_COMPARE(adapter.connection(), DeviceAdapter::Connection::Failed);
        QVERIFY(!adapter.lastError().isEmpty());
        // Sans liaison, l'état du flux est inconnu : on ne garde pas « en direct ».
        QVERIFY(!adapter.isStreamKnown());
        QVERIFY(!adapter.isStreamActive());
        QVERIFY(adapter.capabilities().isEmpty());
    }

    void disconnectIsCleanAndReconnectWorks()
    {
        ObsSimulator simulator;
        QVERIFY(simulator.listen(0));
        ObsWebSocketAdapter adapter;
        adapter.setPort(simulator.port());

        for (int i = 0; i < 2; ++i) {
            adapter.connectDevice();
            QVERIFY(waitSettled(adapter, 5000));
            QVERIFY(adapter.isConnected());
            adapter.disconnectDevice();
            QCOMPARE(adapter.connection(), DeviceAdapter::Connection::Disconnected);
            QVERIFY(adapter.lastError().isEmpty());
        }
    }
};

QTEST_GUILESS_MAIN(ObsAdapterTest)
#include "tst_obs_adapter.moc"
