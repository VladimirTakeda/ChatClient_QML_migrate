import QtQuick
import QtQuick.Controls.Basic
import Qt5Compat.GraphicalEffects

import StyleModule 1.0
import ChatClient_QML 1.0

Item {
    property alias __listViewDisplayPanel: listViewDisplayPanel_id
    id: root_id

    readonly property string _chatFontFamily: {
        switch (Qt.platform.os) {
        case "osx": return "SF Pro Text"
        case "windows": return "Segoe UI"
        default: return ""
        }
    }
    readonly property int _textPixelSize: 15
    readonly property int _metaPixelSize: 12
    readonly property int _horizPad: 12
    readonly property int _vertPad: 7
    readonly property int _bubbleRadius: 12
    readonly property int _bubbleMarginX: 10
    // minimal gap between the end of the text and the time on the same line
    readonly property int _metaGap: 10
    // how much lower than the text the time sits when it shares its last line
    readonly property int _metaDrop: 3

    Component {
        id: messageDelegate

        Item {
            id: delegateRoot
            width: listViewDisplayPanel_id.width
            height: bubble_id.height

            readonly property bool isMyMessage: model.isMyMessage
            readonly property bool hasImage: (model.attachments ? model.attachments.length : 0) > 0
            readonly property bool hasText: (model.message || "").length > 0
            readonly property int maxBubbleWidth: Math.min(540, Math.round(listViewDisplayPanel_id.width * 0.68))

            // Hidden measurement: natural (unwrapped) text width.
            // Used to decide how wide the bubble is without a layout cycle.
            Text {
                id: textMeasure_id
                visible: false
                text: delegateRoot.hasText ? model.message : ""
                textFormat: Text.PlainText
                font.family: root_id._chatFontFamily
                font.pixelSize: root_id._textPixelSize
            }

            // Width required to render text + meta on a single line.
            readonly property int inlineWidth:
                Math.ceil(textMeasure_id.implicitWidth + metaRow_id.implicitWidth)
                + root_id._horizPad * 2 + root_id._metaGap

            // Text + meta do not fit on a line even in the widest bubble: the
            // bubble is as wide as allowed and the text wraps.
            readonly property bool wrapNeeded:
                delegateRoot.hasText && inlineWidth > delegateRoot.maxBubbleWidth

            // Where the text ends: the end of its last line. positionToRectangle()
            // is a function, not a property, so everything the layout depends on
            // is read first: that re-evaluates the binding when the text is laid
            // out again.
            readonly property rect textEnd: {
                messageText_id.width
                messageText_id.contentWidth
                messageText_id.contentHeight
                messageText_id.length
                return messageText_id.positionToRectangle(messageText_id.length)
            }

            // Like in Telegram: the meta shares the last line of the text when
            // there is room for it, otherwise it goes under the text. (1 px is a
            // tolerance for rounding.)
            readonly property bool metaOnLastLine:
                delegateRoot.hasText
                && textEnd.x + root_id._metaGap + metaRow_id.implicitWidth
                <= messageText_id.width + 1

            Rectangle {
                id: bubble_id
                color: delegateRoot.isMyMessage ? Style.bubble_out_color : Style.bubble_in_color
                radius: root_id._bubbleRadius
                x: delegateRoot.isMyMessage
                   ? (delegateRoot.width - width - root_id._bubbleMarginX)
                   : root_id._bubbleMarginX

                width: {
                    if (delegateRoot.hasImage) {
                        // The picture sets the width of the bubble, the caption wraps
                        // inside it. The width of the picture is unknown until it has
                        // been loaded: a bubble with a caption takes the maximum width
                        // for that time, so the caption is not squeezed into nothing.
                        if (image_id.width > 0 || !delegateRoot.hasText)
                            return image_id.width
                        return delegateRoot.maxBubbleWidth
                    }
                    if (delegateRoot.hasText) {
                        return delegateRoot.wrapNeeded
                                ? delegateRoot.maxBubbleWidth
                                : delegateRoot.inlineWidth
                    }
                    return 0
                }

                height: {
                    var h = 0
                    if (delegateRoot.hasImage) h += image_id.height
                    if (delegateRoot.hasText) {
                        h += root_id._vertPad * 2 + messageText_id.implicitHeight
                        if (!delegateRoot.metaOnLastLine) {
                            h += metaRow_id.implicitHeight + 2
                        }
                    }
                    return h
                }

                Image {
                    id: image_id
                    visible: delegateRoot.hasImage
                    anchors.top: parent.top
                    anchors.left: parent.left
                    width: {
                        if (!delegateRoot.hasImage) return 0
                        var ar = sourceSize.width / sourceSize.height
                        return ar >= 1
                                ? Math.min(400, sourceSize.width)
                                : Math.min(300 * ar, sourceSize.width)
                    }
                    height: {
                        if (!delegateRoot.hasImage) return 0
                        var ar = sourceSize.width / sourceSize.height
                        return ar >= 1
                                ? width / ar
                                : Math.min(300, sourceSize.height)
                    }
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    cache: true
                    source: delegateRoot.hasImage
                            ? Qt.resolvedUrl(ChatHistoryModel.imagesPath + model.attachments[0])
                            : ""

                    layer.enabled: delegateRoot.hasImage
                    layer.effect: OpacityMask {
                        maskSource: Rectangle {
                            width: image_id.width
                            height: image_id.height
                            // Round only the top corners when text follows below;
                            // round all four for image-only bubbles.
                            radius: delegateRoot.hasText ? 0 : root_id._bubbleRadius
                        }
                    }
                }

                TextEdit {
                    id: messageText_id
                    visible: delegateRoot.hasText
                    anchors.left: parent.left
                    anchors.leftMargin: root_id._horizPad
                    anchors.right: parent.right
                    anchors.rightMargin: root_id._horizPad
                    anchors.top: image_id.visible ? image_id.bottom : parent.top
                    anchors.topMargin: root_id._vertPad

                    text: model.message || ""
                    wrapMode: TextEdit.Wrap
                    readOnly: true
                    selectByMouse: true
                    color: "#000000"
                    font.family: root_id._chatFontFamily
                    font.pixelSize: root_id._textPixelSize
                    textFormat: TextEdit.PlainText
                }

                // Meta backdrop — only drawn on image-only bubbles so the
                // white time stays legible on any image.
                Rectangle {
                    visible: delegateRoot.hasImage && !delegateRoot.hasText
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 6
                    width: metaRow_id.implicitWidth + 10
                    height: metaRow_id.implicitHeight + 4
                    radius: height / 2
                    color: "#60000000"
                }

                Row {
                    id: metaRow_id
                    spacing: 3
                    anchors.right: parent.right
                    anchors.rightMargin: (delegateRoot.hasImage && !delegateRoot.hasText)
                                         ? 11
                                         : root_id._horizPad
                    anchors.bottom: (delegateRoot.hasImage && !delegateRoot.hasText)
                                    || !delegateRoot.metaOnLastLine
                                    ? parent.bottom
                                    : messageText_id.bottom
                    anchors.bottomMargin: {
                        if (delegateRoot.hasImage && !delegateRoot.hasText) return 8
                        if (!delegateRoot.metaOnLastLine) return root_id._vertPad
                        // on the last line of the text, a bit lower than its baseline
                        return -root_id._metaDrop
                    }

                    Text {
                        text: model.messageTime || ""
                        color: (delegateRoot.hasImage && !delegateRoot.hasText)
                               ? "#FFFFFF"
                               : (delegateRoot.isMyMessage
                                  ? Style.bubble_meta_out_color
                                  : Style.bubble_meta_in_color)
                        font.family: root_id._chatFontFamily
                        font.pixelSize: root_id._metaPixelSize
                    }
                    Text {
                        visible: delegateRoot.isMyMessage
                        text: "✓"
                        color: (delegateRoot.hasImage && !delegateRoot.hasText)
                               ? "#FFFFFF"
                               : Style.bubble_meta_out_color
                        font.family: root_id._chatFontFamily
                        font.pixelSize: root_id._metaPixelSize
                        font.bold: true
                    }
                }
            }
        }
    }

    ListView {
        id: listViewDisplayPanel_id
        anchors.fill: parent
        anchors.leftMargin: 4
        anchors.rightMargin: 4
        clip: true
        spacing: 3
        model: ChatHistoryModel
        delegate: messageDelegate

        // True while the list keeps the end of the chat in sight. It is switched on
        // by scrollToBottom() and off when the user scrolls by hand. A single
        // positionViewAtEnd() is not enough: rows with pictures change their height
        // when the picture has been loaded (asynchronously), so the end moves away
        // after the list was positioned and the last messages stay out of view.
        property bool followEnd: false

        onContentHeightChanged: {
            if (followEnd)
                positionViewAtEnd()
        }
        // the user takes control (drag, flick, mouse wheel) ...
        onMovementStarted: followEnd = false
        // ... and gives it back by scrolling to the very end
        onMovementEnded: followEnd = atYEnd

        ScrollBar.vertical: ScrollBar {
            active: pressed || listViewDisplayPanel_id.moving
            opacity: active ? 1 : 0
            policy: ScrollBar.AsNeeded
            width: 8
            background: Rectangle {
                color: "#E0E0E0"
            }
            // dragging the scroll bar is not reported by movementStarted
            onPressedChanged: listViewDisplayPanel_id.followEnd =
                              !pressed && listViewDisplayPanel_id.atYEnd
        }

        Connections {
            target: ChatHistoryModel
            function onScrollToBottom() {
                listViewDisplayPanel_id.followEnd = true
                listViewDisplayPanel_id.positionViewAtEnd()
            }
        }
    }
}
