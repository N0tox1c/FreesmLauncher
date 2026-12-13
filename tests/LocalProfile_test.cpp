// SPDX-License-Identifier: GPL-3.0-only
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QFile>
#include <QTest>
#include "minecraft/auth/MinecraftAccount.h"
#include "minecraft/auth/AccountList.h"

class LocalProfileTest : public QObject {
    Q_OBJECT
private slots:
    void roundTrip()
    {
        auto profile = MinecraftAccount::createOffline("Steve");
        QVERIFY(profile);
        QCOMPARE(profile->profileId(), QString("5627dd98e6be3c21b8a8e92344183641"));
        QCOMPARE(profile->accountState(), AccountState::Offline);
        QVERIFY(!profile->shouldRefresh());
        auto json = profile->saveToJson();
        QVERIFY(!json.contains("msa"));
        QVERIFY(!json.contains("ygg"));
        QVERIFY(!json.contains("entitlement"));
        auto loaded = MinecraftAccount::loadFromJsonV3(json);
        QVERIFY(loaded);
        QCOMPARE(loaded->profileName(), profile->profileName());
        QCOMPARE(loaded->profileId(), profile->profileId());
        auto session = std::make_shared<AuthSession>();
        profile->fillSession(session, nullptr);
        QCOMPARE(session->player_name, QString("Steve"));
        QCOMPARE(session->access_token, QString("0"));
        QCOMPARE(session->account_type, QString("offline"));
        QVERIFY(!session->wants_authlib_injector);
        QVERIFY(!session->wants_ely_patch);
    }

    void rejectsRemoteProfiles()
    {
        auto profile = MinecraftAccount::createOffline("Player");
        QVERIFY(profile);
        auto json = profile->saveToJson();
        for (const QString type : {QString("MSA"), QString("Elyby"), QString("Custom")}) {
            json["type"] = type;
            QVERIFY(!MinecraftAccount::loadFromJsonV3(json));
        }
        QVERIFY(!MinecraftAccount::createOffline(" "));
        QVERIFY(!MinecraftAccount::createOffline("Player\nOther"));
        QVERIFY(!MinecraftAccount::createOffline(QString("Player") + QChar(0x2028)));
        QVERIFY(MinecraftAccount::createOffline("Local_User"));
    }

    void legacyImport()
    {
        auto profile = MinecraftAccount::createOffline("LocalUser");
        QVERIFY(profile);
        auto local = profile->saveToJson();
        local["active"] = true;
        local["ygg"] = QJsonObject{{"token", "legacy-value"}};
        auto remote = local;
        remote["type"] = "MSA";
        QJsonObject root{{"formatVersion", 3}, {"accounts", QJsonArray{remote, local, local}}};
        AccountList list;
        QVERIFY(list.loadV3(root, true));
        QCOMPARE(list.count(), 1);
        QVERIFY(list.defaultAccount());
        QCOMPARE(list.defaultAccount()->profileName(), QString("LocalUser"));
        QVERIFY(!list.at(0)->saveToJson().contains("ygg"));
        QVERIFY(!AccountIdentifier(profile->profileId(), "msa").isValid());
        QVERIFY(!AccountIdentifier(QString(32, QChar('z')), "offline").isValid());
        QVERIFY(!AccountIdentifier(profile->profileId(), "offline", "https://example.invalid").isValid());
    }

    void corruptStoreIsPreserved()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("local-accounts.json");
        const QByteArray original("{ invalid json");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(original), qint64(original.size()));
        file.close();
        AccountList list;
        list.setListFilePath(path, true);
        QVERIFY(!list.loadList());
        list.addAccount(MinecraftAccount::createOffline("Player"));
        QVERIFY(!list.saveList());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), original);
    }

    void rejectsMalformedLocalStoreWithoutReset()
    {
        AccountList list;
        auto profile = MinecraftAccount::createOffline("Player");
        list.addAccount(profile);
        list.setDefaultAccount(profile);
        auto invalid = profile->saveToJson();
        invalid["type"] = "MSA";
        QJsonObject root{{"formatVersion", 3}, {"accounts", QJsonArray{invalid}}};
        QVERIFY(!list.loadV3(root));
        QCOMPARE(list.count(), 1);
        QCOMPARE(list.defaultAccount()->profileName(), QString("Player"));
        QVERIFY(!list.at(-1));
        QVERIFY(!list.at(1));
    }

    void profileLifetimeAndDuplicates()
    {
        AccountList list;
        auto original = MinecraftAccount::createOffline("Player");
        auto duplicate = MinecraftAccount::createOffline("Player");
        QVERIFY(original);
        QVERIFY(duplicate);
        list.addAccount(original);
        list.setDefaultAccount(original);
        list.addAccount(duplicate);
        QCOMPARE(list.count(), 1);
        QVERIFY(list.at(0) == original);
        QVERIFY(list.defaultAccount() == original);
        {
            UseLock use(original.get());
            QVERIFY(original->isInUse());
            list.removeAccount(list.index(0, 0));
            QCOMPARE(list.count(), 1);
        }
        QVERIFY(!original->isInUse());
        list.removeAccount(list.index(0, 0));
        QCOMPARE(list.count(), 0);
        QVERIFY(!list.defaultAccount());
    }

    void listPersistence()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("local-accounts.json");
        AccountList list;
        list.setListFilePath(path, true);
        auto first = MinecraftAccount::createOffline("PlayerOne");
        auto second = MinecraftAccount::createOffline("PlayerTwo");
        list.addAccount(first);
        list.addAccount(second);
        list.setDefaultAccount(second);
        QVERIFY(list.saveList());
        AccountList restored;
        restored.setListFilePath(path);
        QVERIFY(restored.loadList());
        QCOMPARE(restored.count(), 2);
        QVERIFY(restored.defaultAccount());
        QCOMPARE(restored.defaultAccount()->profileName(), QString("PlayerTwo"));
        QVERIFY(restored.loadList());
        QCOMPARE(restored.count(), 2);
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        QVERIFY(!bytes.contains("refresh_token"));
        QVERIFY(!bytes.contains("entitlement"));
    }
};
QTEST_GUILESS_MAIN(LocalProfileTest)
#include "LocalProfile_test.moc"
