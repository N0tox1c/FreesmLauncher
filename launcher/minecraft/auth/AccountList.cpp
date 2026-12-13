// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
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

#include "AccountList.h"
#include "AccountData.h"
#include <utility>

#include <QDir>
#include <QFile>
#include <QIODevice>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QTextStream>
#include <QTimer>
#include "Json.h"

#include <QDebug>

#include <FileSystem.h>
#include <QSaveFile>

enum AccountListVersion { LocalProfileList = 3 };

AccountList::AccountList(QObject* parent) : QAbstractListModel(parent)
{

}

AccountList::~AccountList() noexcept {}

AccountFindResult AccountList::findAccountById(const AccountIdentifier& id) const
{
    if (!id.isValid()) {
        return { -1, AccountFindError::InvalidId };
    }

    int idx = -1;

    for (int i = 0; i < count(); i++) {
        MinecraftAccountPtr account = at(i);
        if (id.matches(*account)) {
            if (idx == -1) {
                idx = i;
            } else {
                return { -1, AccountFindError::Ambiguous };
            }
        }
    }

    if (idx == -1) {
        return { -1, AccountFindError::NotFound };
    }

    return { idx, AccountFindError::NoError };
}

MinecraftAccountPtr AccountList::getAccountByProfileName(const QString& profileName) const
{
    for (int i = 0; i < count(); i++) {
        MinecraftAccountPtr account = at(i);
        if (account->profileName() == profileName) {
            return account;
        }
    }
    return nullptr;
}

const MinecraftAccountPtr AccountList::at(int i) const
{
    return i >= 0 && i < m_accounts.size() ? m_accounts.at(i) : MinecraftAccountPtr(nullptr);
}

void AccountList::addAccount(const MinecraftAccountPtr account)
{
    if (!account || account->accountType() != AccountType::Offline || !account->hasProfile())
        return;
    // NOTE: Do not allow adding something that's already there. We shouldn't let it continue
    // because of the signal / slot connections after this.
    if (m_accounts.contains(account)) {
        qDebug() << "Tried to add account that's already on the accounts list!";
        return;
    }

    // hook up notifications for changes in the account
    connect(account.get(), &MinecraftAccount::changed, this, &AccountList::accountChanged);
    connect(account.get(), &MinecraftAccount::activityChanged, this, &AccountList::accountActivityChanged);

    // override/replace existing account with the same ID
    auto existingAccount = findAccountById(AccountIdentifier{ *account });
    if (existingAccount.found()) {
        qDebug() << "Replacing old account with a new one with the same profile ID!";

        auto idx = existingAccount.index;
        MinecraftAccountPtr existingAccountPtr = m_accounts[idx];
        if (existingAccountPtr->isInUse()) {
            account->disconnect(this);
            return;
        }
        m_accounts[idx] = account;
        if (m_defaultAccount == existingAccountPtr) {
            m_defaultAccount = account;
        }
        // disconnect notifications for changes in the account being replaced
        existingAccountPtr->disconnect(this);
        emit dataChanged(index(idx), index(idx, columnCount(QModelIndex()) - 1));
        onListChanged();
        return;
    }

    // if we don't have this profileId yet, add the account to the end
    int row = m_accounts.count();
    qDebug() << "Inserting account at index" << row;

    beginInsertRows(QModelIndex(), row, row);
    m_accounts.append(account);
    endInsertRows();

    onListChanged();
}

void AccountList::removeAccount(QModelIndex index)
{
    int row = index.row();
    if (index.isValid() && row >= 0 && row < m_accounts.size()) {
        auto& account = m_accounts[row];
        if (account->isInUse())
            return;
        const bool removedDefault = account == m_defaultAccount;
        if (removedDefault)
            m_defaultAccount = nullptr;
        account->disconnect(this);

        beginRemoveRows(QModelIndex(), row, row);
        m_accounts.removeAt(index.row());
        endRemoveRows();
        onListChanged();
        if (removedDefault)
            emit defaultAccountChanged();
    }
}

void AccountList::moveAccount(QModelIndex index, int delta)
{
    const int row = index.row();
    const int newRow = row + delta;
    if (index.isValid() && row >= 0 && row < m_accounts.size() && delta != 0 && newRow >= 0 && newRow < m_accounts.size()) {
        // Qt is stupid, https://doc.qt.io/qt-6/qabstractitemmodel.html#beginMoveRows
        const int modelDestinationRow = (newRow > row) ? newRow + 1 : newRow;

        if (beginMoveRows(QModelIndex(), row, row, QModelIndex(), modelDestinationRow)) {
            m_accounts.move(row, newRow);
            endMoveRows();

            onListChanged();
        } else {
            qCritical().noquote() << "AccountList: failed to move account from" << row << "to" << newRow
                                  << QString("(%1 accounts in total)").arg(this->count());
        }
    }
}

MinecraftAccountPtr AccountList::defaultAccount() const
{
    return m_defaultAccount;
}

void AccountList::setDefaultAccount(MinecraftAccountPtr newAccount)
{
    if ((newAccount && !m_accounts.contains(newAccount)) || m_defaultAccount == newAccount)
        return;
    const auto previous = m_accounts.indexOf(m_defaultAccount);
    const auto next = m_accounts.indexOf(newAccount);
    m_defaultAccount = newAccount;
    if (previous >= 0)
        emit dataChanged(index(previous), index(previous, NUM_COLUMNS - 1));
    if (next >= 0)
        emit dataChanged(index(next), index(next, NUM_COLUMNS - 1));
    onDefaultAccountChanged();
}

void AccountList::accountChanged()
{
    // the list changed. there is no doubt.
    onListChanged();
}

void AccountList::accountActivityChanged(bool active)
{
    MinecraftAccount* account = qobject_cast<MinecraftAccount*>(sender());
    bool found = false;
    for (int i = 0; i < count(); i++) {
        if (at(i).get() == account) {
            emit dataChanged(index(i), index(i, columnCount(QModelIndex()) - 1));
            found = true;
            break;
        }
    }
    if (found) {
        emit listActivityChanged();
        if (active) {
            beginActivity();
        } else {
            endActivity();
        }
    }
}

void AccountList::onListChanged()
{
    if (m_autosave)
        // TODO: Alert the user if this fails.
        saveList();

    emit listChanged();
}

void AccountList::onDefaultAccountChanged()
{
    if (m_autosave)
        saveList();

    emit defaultAccountChanged();
}

int AccountList::count() const
{
    return m_accounts.count();
}

QString getAccountStatus(AccountState status)
{
    switch (status) {
        case AccountState::Unchecked:
            return QObject::tr("Unchecked", "Account status");
        case AccountState::Offline:
            return QObject::tr("Offline", "Account status");
        case AccountState::Online:
            return QObject::tr("Ready", "Account status");
        case AccountState::Working:
            return QObject::tr("Working", "Account status");
        case AccountState::Errored:
            return QObject::tr("Errored", "Account status");
        case AccountState::Expired:
            return QObject::tr("Expired", "Account status");
        case AccountState::Disabled:
            return QObject::tr("Disabled", "Account status");
        case AccountState::Gone:
            return QObject::tr("Gone", "Account status");
        default:
            return QObject::tr("Unknown", "Account status");
    }
}

QVariant AccountList::data(const QModelIndex& index, int role) const
{
    if (!index.isValid())
        return QVariant();

    if (index.row() < 0 || index.row() >= count())
        return QVariant();

    MinecraftAccountPtr account = at(index.row());

    switch (role) {
        case Qt::SizeHintRole:
            if (index.column() == ProfileNameColumn) {
                return QSize(0, 30);
            }

            return QVariant();
        case Qt::DecorationRole:
            if (index.column() == ProfileNameColumn) {
                auto face = account->getFace(24, 24);

                if (!face.isNull()) {
                    return face;
                } else {
                    return QIcon::fromTheme("noaccount").pixmap(24, 24);
                }
            }

            return QVariant();
        case Qt::DisplayRole:
            switch (index.column()) {
                case ProfileNameColumn:
                    return account->profileName();
                case TypeColumn:
                    return tr("Local", "Account type");
                case StatusColumn:
                    return getAccountStatus(account->accountState());
                default:
                    return QVariant();
            }

        case PointerRole:
            return QVariant::fromValue(account);

        case Qt::CheckStateRole:
            if (index.column() == ProfileNameColumn)
                return account == m_defaultAccount ? Qt::Checked : Qt::Unchecked;
            return QVariant();

        default:
            return QVariant();
    }
}

QVariant AccountList::headerData(int section, [[maybe_unused]] Qt::Orientation orientation, int role) const
{
    switch (role) {
        case Qt::DisplayRole:
            switch (section) {
                case ProfileNameColumn:
                    return tr("Username");
                case TypeColumn:
                    return tr("Type");
                case StatusColumn:
                    return tr("Status");
                default:
                    return QVariant();
            }

        case Qt::ToolTipRole:
            switch (section) {
                case ProfileNameColumn:
                    return tr("Minecraft username associated with the account.");
                case TypeColumn:
                    return tr("Local player profile");
                case StatusColumn:
                    return tr("Current status of the account.");
                default:
                    return QVariant();
            }

        default:
            return QVariant();
    }
}

int AccountList::rowCount(const QModelIndex& parent) const
{
    // Return count
    return parent.isValid() ? 0 : count();
}

int AccountList::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : NUM_COLUMNS;
}

Qt::ItemFlags AccountList::flags(const QModelIndex& index) const
{
    if (index.row() < 0 || index.row() >= rowCount(index.parent()) || !index.isValid()) {
        return Qt::NoItemFlags;
    }

    return Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

bool AccountList::setData(const QModelIndex& idx, const QVariant& value, int role)
{
    if (idx.row() < 0 || idx.row() >= rowCount(idx.parent()) || !idx.isValid()) {
        return false;
    }

    if (role == Qt::CheckStateRole) {
        if (value == Qt::Checked) {
            MinecraftAccountPtr account = at(idx.row());
            setDefaultAccount(account);
        } else if (m_defaultAccount == at(idx.row()))
            setDefaultAccount(nullptr);
    }

    emit dataChanged(idx, index(idx.row(), columnCount(QModelIndex()) - 1));
    return true;
}

bool AccountList::loadList()
{
    if (m_listFilePath.isEmpty())
        return false;
    const QFileInfo info(m_listFilePath);
    if (!info.exists() && !info.isSymLink())
        return false;

    // A failed read must never authorize an autosave over existing data.
    m_writeBlocked = true;
    QFile file(m_listFilePath);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "Cannot read local profile store:" << file.errorString();
        return false;
    }
    const auto bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        qWarning() << "Cannot completely read local profile store:" << file.errorString();
        return false;
    }
    const auto json = Json::requireObject(bytes, "local profile list");
    if (!json) {
        qWarning() << "Cannot parse local profile store:" << json.error();
        return false;
    }
    auto root = json.value();
    if (root.value("formatVersion").toInt() != AccountListVersion::LocalProfileList || !loadV3(root)) {
        qWarning() << "Invalid profile store; existing file left unchanged.";
        return false;
    }
    m_writeBlocked = false;
    return true;
}

bool AccountList::loadV3(QJsonObject& root, bool importLegacy)
{
    if (!root.value("accounts").isArray())
        return false;

    QList<MinecraftAccountPtr> loaded;
    MinecraftAccountPtr selected;
    QSet<QString> ids;
    for (const auto value : root.value("accounts").toArray()) {
        const auto object = value.toObject();
        auto profile = MinecraftAccount::loadFromJsonV3(object);
        if (!profile) {
            if (importLegacy)
                continue;
            return false;
        }
        if (ids.contains(profile->profileId()))
            continue;
        ids.insert(profile->profileId());
        loaded.append(profile);
        if (object.value("active").toBool(false))
            selected = profile;
    }

    beginResetModel();
    for (const auto& account : m_accounts)
        account->disconnect(this);
    m_accounts = std::move(loaded);
    m_defaultAccount = selected;
    for (const auto& account : m_accounts) {
        connect(account.get(), &MinecraftAccount::changed, this, &AccountList::accountChanged);
        connect(account.get(), &MinecraftAccount::activityChanged, this, &AccountList::accountActivityChanged);
    }
    endResetModel();
    return true;
}

bool AccountList::saveList()
{
    if (m_writeBlocked) {
        qWarning() << "Profile store is protected after a failed read; changes are not persisted.";
        return false;
    }
    if (m_listFilePath.isEmpty()) {
        qCritical() << "Can't save local profile list. No file path given and no default set.";
        return false;
    }

    // make sure the parent folder exists
    if (!FS::ensureFilePathExists(m_listFilePath))
        return false;

    // Never delete an unexpected directory at the profile path.
    if (QFileInfo(m_listFilePath).isDir())
        return false;

    qDebug() << "Writing account list to" << m_listFilePath;

    qDebug() << "Building JSON data structure.";
    // Build the JSON document to write to the list file.
    QJsonObject root;

    root.insert("formatVersion", AccountListVersion::LocalProfileList);

    // Build a list of accounts.
    qDebug() << "Building account array.";
    QJsonArray accounts;
    for (MinecraftAccountPtr account : m_accounts) {
        QJsonObject accountObj = account->saveToJson();
        if (m_defaultAccount == account) {
            accountObj["active"] = true;
        }
        accounts.append(accountObj);
    }

    // Insert the account list into the root object.
    root.insert("accounts", accounts);

    // Create a JSON document object to convert our JSON to bytes.
    QJsonDocument doc(root);

    // Now that we're done building the JSON object, we can write it to the file.
    qDebug() << "Writing account list to file.";
    QSaveFile file(m_listFilePath);

    // Try to open the file and fail if we can't.
    // TODO: We should probably report this error to the user.
    if (!file.open(QIODevice::WriteOnly)) {
        qCritical() << QString("Failed to save the account list file %1 (%2).").arg(m_listFilePath).arg(file.errorString()).toUtf8();
        return false;
    }

    // Write the JSON to the file.
    const auto bytes = doc.toJson();
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        return false;
    }
    file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
    if (file.commit()) {
        qDebug() << "Saved account list to" << m_listFilePath;
        return true;
    } else {
        qDebug() << "Failed to save accounts to" << m_listFilePath << "error:" << file.errorString();
        return false;
    }
}

void AccountList::setListFilePath(QString path, bool autosave)
{
    if (m_listFilePath != path)
        m_writeBlocked = false;
    m_listFilePath = path;
    m_autosave = autosave;
}

bool AccountList::anyAccountIsValid()
{
    for (const auto& account : m_accounts) {
        if (account->accountType() == AccountType::Offline && account->hasProfile())
            return true;
    }
    return false;
}







bool AccountList::isActive() const
{
    return m_activityCount != 0;
}

void AccountList::beginActivity()
{
    bool activating = m_activityCount == 0;
    m_activityCount++;
    if (activating) {
        emit activityChanged(true);
    }
}

void AccountList::endActivity()
{
    if (m_activityCount == 0) {
        qWarning() << "Activity count would become below zero";
        return;
    }
    bool deactivating = m_activityCount == 1;
    m_activityCount--;
    if (deactivating) {
        emit activityChanged(false);
    }
}
