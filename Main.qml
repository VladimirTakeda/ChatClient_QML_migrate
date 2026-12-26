import QtQuick
import QtQuick.Controls
import ChatClient_QML 1.0

ApplicationWindow {
    id: appWindow_id
    width: 1034
    height: 734
    visible: true
    title: qsTr("ChatClient")

    //TODO: main window shrinks inner elements during collapsing
    minimumWidth: appWindow_id.width - 500
    minimumHeight: 500

    // The connection to the server is made once, when the application starts
    Component.onCompleted: ChatClient.connectToServer()

    StackView{
        id: mainWindowStack_id
        anchors.fill: parent
        initialItem: ChatClient.isUserRegistered() ? "qml/MainWidget.qml" : "qml/StartWidget.qml"
    }
    Item{
        focus: true
        Keys.onEscapePressed: {Qt.quit()}
    }

    Connections {
        target: Qt.application
        function onAboutToQuit() {
            ChatClient.saveDialogs()
        }
    }

    Connections {
        target: ChatClient
        function onGoToMainWidget() {
            mainWindowStack_id.replace("qrc:/ChatClient/ChatClient_QML/qml/MainWidget.qml")
        }
        function onGoToStartWidget() {
            mainWindowStack_id.replace("qrc:/ChatClient/ChatClient_QML/qml/StartWidget.qml")
        }
    }
}
