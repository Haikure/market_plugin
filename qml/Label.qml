import QtQuick 2.12

Text {
    font.family: theme.fontFamily
    font.pixelSize: theme.textSize
    color: theme.text
    textFormat: Text.PlainText
    verticalAlignment: Text.AlignVCenter
    elide: wrapMode === Text.NoWrap ? Text.ElideRight : Text.ElideNone
}
