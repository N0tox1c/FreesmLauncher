// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (C) 2023 TheKodeToad <TheKodeToad@proton.me>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include "LaunchController.h"
#include "Application.h"
#include "minecraft/auth/AccountData.h"
#include "minecraft/auth/AccountList.h"

#include "net/NetUtils.h"
#include "ui/InstanceWindow.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/dialogs/ProfileSelectDialog.h"
#include "ui/dialogs/ProgressDialog.h"

#include <QCheckBox>
#include <QInputDialog>
#include <QList>
#include <QPushButton>
#include <utility>

#include "BuildConfig.h"
#include "JavaCommon.h"
#include "launch/steps/TextPrint.h"
#include "tasks/Task.h"
#include "ui/dialogs/ChooseOfflineNameDialog.h"

LaunchController::LaunchController() = default;

void LaunchController::executeTask()
{
    if (!m_instance) {
        emitFailed(tr("No instance specified!"));
        return;
    }

    if (!JavaCommon::checkJVMArgs(m_instance->settings()->get("JvmArgs").toString(), m_parentWidget)) {
        emitFailed(tr("Invalid Java arguments specified. Please fix this first."));
        return;
    }

    login();
}

void LaunchController::decideAccount()
{
    if (m_accountToUse && m_accountToUse->accountType() == AccountType::Offline && m_accountToUse->hasProfile())
        return;
    m_accountToUse = nullptr;
    auto* accounts = APPLICATION->accounts();
    const auto instanceId = m_instance->settings()->get("UseAccountForInstance").toBool()
        ? m_instance->settings()->get("InstanceAccountId").toString() : QString();
    const auto instanceAccount = accounts->findAccountById(AccountIdentifier{ instanceId });
    m_accountToUse = instanceAccount.found() ? accounts->at(instanceAccount.index) : accounts->defaultAccount();
    if (m_accountToUse)
        return;
    if (accounts->anyAccountIsValid()) {
        ProfileSelectDialog dialog(tr("Which local profile would you like to use?"), ProfileSelectDialog::GlobalDefaultCheckbox,
                                   m_parentWidget);
        if (dialog.exec() != QDialog::Accepted)
            return;
        m_accountToUse = dialog.selectedAccount();
        if (dialog.useAsGlobalDefault() && m_accountToUse)
            accounts->setDefaultAccount(m_accountToUse);
        return;
    }
    ChooseOfflineNameDialog dialog(tr("Enter a local player name."), m_parentWidget);
    if (dialog.exec() != QDialog::Accepted)
        return;
    m_accountToUse = MinecraftAccount::createOffline(dialog.getUsername());
    if (m_accountToUse) {
        accounts->addAccount(m_accountToUse);
        accounts->setDefaultAccount(m_accountToUse);
    }
}

LaunchDecision LaunchController::decideLaunchMode()
{
    if (m_wantedLaunchMode == LaunchMode::Demo) {
        m_actualLaunchMode = LaunchMode::Demo;
        return LaunchDecision::Continue;
    }
    if (!m_accountToUse || m_accountToUse->accountType() != AccountType::Offline || !m_accountToUse->hasProfile())
        return LaunchDecision::Abort;
    m_actualLaunchMode = m_wantedLaunchMode;
    return LaunchDecision::Continue;
}


QString LaunchController::askOfflineName(const QString& playerName, bool* ok)
{
    if (ok)
        *ok = false;
    ChooseOfflineNameDialog dialog(tr("Choose your demo player name"), m_parentWidget);
    dialog.setUsername(playerName);
    if (dialog.exec() != QDialog::Accepted)
        return {};
    if (ok)
        *ok = true;
    return dialog.getUsername();
}

void LaunchController::login()
{
    if (m_wantedLaunchMode != LaunchMode::Demo)
        decideAccount();
    if (decideLaunchMode() == LaunchDecision::Abort) {
        emitAborted();
        return;
    }
    m_session = std::make_shared<AuthSession>();
    m_session->launchMode = m_actualLaunchMode;
    if (m_actualLaunchMode == LaunchMode::Demo) {
        bool ok = false;
        const auto name = askOfflineName("Player", &ok);
        if (!ok) {
            emitAborted();
            return;
        }
        m_session->MakeDemo(name, MinecraftAccount::uuidFromUsername(name).toString(QUuid::Id128));
    } else {
        m_accountToUse->fillSession(m_session, m_instance->settings());
        if (m_actualLaunchMode == LaunchMode::Offline && !m_offlineName.isEmpty()) {
            if (!MinecraftAccount::isUsableLocalName(m_offlineName)) {
                emitFailed(tr("Invalid local player name."));
                return;
            }
            m_session->MakeOffline(m_offlineName);
            m_session->uuid = MinecraftAccount::uuidFromUsername(m_offlineName).toString(QUuid::Id128);
        }
    }
    launchInstance();
}


void LaunchController::launchInstance()
{
    Q_ASSERT(m_instance != nullptr);
    Q_ASSERT(m_session.get() != nullptr);

    if (!m_instance->reloadSettings()) {
        QMessageBox::critical(m_parentWidget, tr("Error!"), tr("Couldn't load the instance profile."));
        emitFailed(tr("Couldn't load the instance profile."));
        return;
    }

    m_launcher = m_instance->createLaunchTask(m_session, m_targetToJoin);
    if (!m_launcher) {
        emitFailed(tr("Couldn't instantiate a launcher."));
        return;
    }

    const auto* console = qobject_cast<InstanceWindow*>(m_parentWidget);
    const auto showConsole = m_instance->settings()->get("ShowConsole").toBool();
    if (!console && showConsole) {
        APPLICATION->showInstanceWindow(m_instance);
    }
    connect(m_launcher, &LaunchTask::readyForLaunch, this, &LaunchController::readyForLaunch);
    connect(m_launcher, &LaunchTask::succeeded, this, &LaunchController::onSucceeded);
    connect(m_launcher, &LaunchTask::failed, this, &LaunchController::onFailed);
    connect(m_launcher, &LaunchTask::requestProgress, this, &LaunchController::onProgressRequested);

    const QString launchDescription = m_actualLaunchMode == LaunchMode::Demo ? "demo" :
        (m_actualLaunchMode == LaunchMode::Offline ? "local profile (cached resources)" : "local profile");
    m_launcher->prependStep(makeShared<TextPrint>(m_launcher, "Launched instance in " + launchDescription + " mode\n", MessageLevel::Launcher));

    // Prepend Version
    {
        auto versionString = QString("%1 version: %2 (%3)")
                                 .arg(BuildConfig.LAUNCHER_DISPLAYNAME, BuildConfig.printableVersionString(), BuildConfig.BUILD_PLATFORM);
        m_launcher->prependStep(makeShared<TextPrint>(m_launcher, versionString + "\n", MessageLevel::Launcher));
    }
    m_launcher->start();
}

void LaunchController::readyForLaunch()
{
    if (!m_profiler) {
        m_launcher->proceed();
        return;
    }

    QString error;
    if (!m_profiler->check(&error)) {
        m_launcher->abort();
        emitFailed("Profiler startup failed!");
        QMessageBox::critical(m_parentWidget, tr("Error!"), tr("Profiler check for %1 failed: %2").arg(m_profiler->name(), error));
        return;
    }
    BaseProfiler* profilerInstance = m_profiler->createProfiler(m_launcher->instance(), this);

    connect(profilerInstance, &BaseProfiler::readyToLaunch, this, [this](const QString& message) {
        QMessageBox msg(m_parentWidget);
        msg.setText(tr("The game launch is delayed until you press the "
                       "button. This is the right time to setup the profiler, as the "
                       "profiler server is running now.\n\n%1")
                        .arg(message));
        msg.setWindowTitle(tr("Waiting."));
        msg.setIcon(QMessageBox::Information);
        msg.setCheckBox(new QCheckBox(tr("Disable profiler on next launch"), &msg));
        msg.addButton(tr("&Launch"), QMessageBox::AcceptRole);
        msg.exec();

        if (msg.checkBox()->isChecked()) {
            m_launcher->instance()->settings()->set("Profiler", "");
        }

        m_launcher->proceed();
    });
    connect(profilerInstance, &BaseProfiler::abortLaunch, this, [this](const QString& message) {
        QMessageBox msg;
        msg.setText(tr("Couldn't start the profiler: %1").arg(message));
        msg.setWindowTitle(tr("Error"));
        msg.setIcon(QMessageBox::Critical);
        msg.addButton(QMessageBox::Ok);
        msg.setModal(true);
        msg.exec();
        m_launcher->abort();
        emitFailed("Profiler startup failed!");
    });
    profilerInstance->beginProfiling(m_launcher);
}

void LaunchController::onSucceeded()
{
    emitSucceeded();
}

void LaunchController::onFailed(QString reason)
{
    if (m_instance->settings()->get("ShowConsoleOnError").toBool()) {
        APPLICATION->showInstanceWindow(m_instance, "console");
    }
    emitFailed(std::move(reason));
}

void LaunchController::onProgressRequested(Task* task) const
{
    ProgressDialog progDialog(m_parentWidget);
    progDialog.showSkipButton();
    m_launcher->proceed();
    progDialog.execWithTask(task);
}

bool LaunchController::abort()
{
    if (!m_launcher) {
        return true;
    }
    if (!m_launcher->canAbort()) {
        return false;
    }
    auto response = CustomMessageBox::selectable(m_parentWidget, tr("Kill Minecraft?"),
                                                 tr("This can cause the instance to get corrupted and should only be used if Minecraft "
                                                    "is frozen for some reason"),
                                                 QMessageBox::Question, QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes)
                        ->exec();
    if (response == QMessageBox::Yes) {
        return m_launcher->abort();
    }
    return false;
}
