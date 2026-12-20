#include "../utils/utils.h"

#include <QIODevice>
#include <limits>
#include "dialog.h"

namespace {
/// A size (in bytes) or a count (of items) read from the file cannot be bigger
/// than the number of bytes that are left in it, otherwise the file is
/// corrupted (or cut): every item takes at least one byte. It also has to fit
/// into int, which readRawData() takes.
bool FitsInRemainingBytes(QDataStream& in, uint64_t value) {
    return in.status() == QDataStream::Ok && in.device() != nullptr &&
           value <= static_cast<uint64_t>(in.device()->bytesAvailable()) &&
           value <= static_cast<uint64_t>(std::numeric_limits<int>::max());
}
}  // namespace

QDataStream& operator<<(QDataStream& out, const Message& message) {
    out << message.isMyMessage;
    const QByteArray text = message.text.toUtf8();
    out << static_cast<uint64_t>(text.size());
    out.writeRawData(text.constData(), static_cast<int>(text.size()));
    out << message.time;

    out << static_cast<uint64_t>(message.attachments.size());
    for (const auto& elem : message.attachments) {
        out << elem;
    }

    return out;
}

QDataStream& operator>>(QDataStream& in, Message& message) {
    in >> message.isMyMessage;
    uint64_t size = 0;
    in >> size;
    if (!FitsInRemainingBytes(in, size)) {
        in.setStatus(QDataStream::ReadCorruptData);
        return in;
    }

    // A zeroed buffer, not garbage memory
    QByteArray text(static_cast<int>(size), '\0');
    if (in.readRawData(text.data(), static_cast<int>(size)) !=
        static_cast<int>(size)) {
        in.setStatus(QDataStream::ReadPastEnd);
        return in;
    }

    message.text = QString::fromUtf8(text);
    in >> message.time;

    uint64_t attachmentsSize = 0;
    in >> attachmentsSize;
    if (!FitsInRemainingBytes(in, attachmentsSize)) {
        in.setStatus(QDataStream::ReadCorruptData);
        return in;
    }

    for (uint64_t i = 0; i < attachmentsSize; ++i) {
        QString attachment;
        in >> attachment;
        if (in.status() != QDataStream::Ok)
            return in;
        message.attachments.push_back(std::move(attachment));
    }
    return in;
}

Dialog::Dialog(int64_t chatId, const QString& name)
    : m_chatId(chatId), m_dialogName(name) {}

size_t Dialog::Size() const {
    return m_messages.size();
}

void Dialog::addMessage(const Message& msg) {
    m_messages.push_back(std::make_shared<Message>(msg));
}

int Dialog::GetChatId() const {
    return m_chatId;
}

QString Dialog::GetName() const {
    if (m_dialogName.has_value())
        return m_dialogName.value();
    return m_InterlocutorName.value();
}

std::shared_ptr<Message> Dialog::GetLastMessage() const {
    return m_messages.empty() ? nullptr : m_messages.back();
}

int Dialog::GetUnreadCount() const {
    return m_unreadCount;
}

std::shared_ptr<Message> Dialog::operator[](size_t index) const {
    if (index >= static_cast<size_t>(m_messages.size()))
        throw std::out_of_range("Dialog::operator[]: index out of range");
    return m_messages[index];
}

QDataStream& operator<<(QDataStream& out, const Dialog& dialog) {
    out << dialog.m_chatId;
    out << dialog.m_unreadCount;
    out << dialog.m_dialogName;
    out << dialog.m_InterlocutorName;

    out << static_cast<uint64_t>(dialog.m_messages.size());

    for (const std::shared_ptr<Message>& msg : dialog.m_messages) {
        out << *msg;
    }
    return out;
}

QDataStream& operator>>(QDataStream& in, Dialog& dialog) {
    in >> dialog.m_chatId;
    in >> dialog.m_unreadCount;
    in >> dialog.m_dialogName;
    in >> dialog.m_InterlocutorName;

    uint64_t messagesCount = 0;
    in >> messagesCount;
    if (!FitsInRemainingBytes(in, messagesCount)) {
        in.setStatus(QDataStream::ReadCorruptData);
        return in;
    }

    for (uint64_t j = 0; j < messagesCount; j++) {
        Message currentMessage;
        in >> currentMessage;
        if (in.status() != QDataStream::Ok) {
            return in;
        }
        dialog.addMessage(currentMessage);
    }

    return in;
}
