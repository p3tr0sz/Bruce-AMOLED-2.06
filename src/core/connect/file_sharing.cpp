#include <sdkconfig.h> // CONFIG_IDF_TARGET_ESP32P4 lives here; must precede the P4 guard below
#if !defined(LITE_VERSION) && !defined(CONFIG_IDF_TARGET_ESP32P4)
#include "file_sharing.h"
#include "core/display.h"
#include <SD.h>
FileSharing::FileSharing() {}

void FileSharing::sendFile() {
    drawMainBorderWithTitle("SEND FILE");

    if (!beginSend()) return;

    File file = selectFile();
    if (!file) {
        displayError("Error selecting file");
        delay(1000);
        return;
    }

    Message message = createFileMessage(file);

    esp_err_t response;
    sendStatus = STARTED;

    drawMainBorderWithTitle("SEND FILE");
    padprintln("");
    padprintln("Sending...");

    delay(100);

    while (file.available()) {
        if (check(EscPress)) sendStatus = ABORTED;

        if (sendStatus == ABORTED || sendStatus == FAILED) {
            message.done = true;
            message.dataSize = 0;
            esp_now_send(dstAddress, (uint8_t *)&message, sizeof(message));
            displayError("Error sending file");
            break;
        }

        size_t bytesRead = file.readBytes(message.data, ESP_DATA_SIZE);
        message.dataSize = bytesRead;
        message.bytesSent = min(message.bytesSent + bytesRead, message.totalBytes);
        message.done = message.bytesSent == message.totalBytes;

        response = esp_now_send(dstAddress, (uint8_t *)&message, sizeof(message));
        if (response != ESP_OK) {
            Serial.printf("Send file response: %s\n", esp_err_to_name(response));
            sendStatus = FAILED;
        }

        progressHandler(file.position(), file.size(), "Sending...");
        delay(100);
    }

    if (message.bytesSent == message.totalBytes) displaySuccess("File sent");

    file.close();
    delay(1000);
}

void FileSharing::receiveFile() {
    drawMainBorderWithTitle("RECEIVE FILE");
    padprintln("");
    padprintln("Waiting...");

    recvFileName = "";
    bool haveTransferSender = false;
    uint8_t transferSender[6] = {};
    clearRecv();
    recvStatus = CONNECTING;

    if (!beginEspnow()) return;

    delay(100);

    while (1) {
        if (check(EscPress)) recvStatus = ABORTED;

        if (recvStatus == ABORTED || recvStatus == FAILED) {
            displayError("Error receiving file");
            break;
        }
        if (recvStatus == SUCCESS) {
            displaySuccess("File received");
            break;
        }

        Message recvFileMessage;
        uint8_t sender[6];
        if (popRecv(recvFileMessage, sender)) {
            // One transfer = one sender, and only file frames: anything else in range is ignored.
            if (!recvFileMessage.isFile) continue;
            if (!haveTransferSender) {
                memcpy(transferSender, sender, 6);
                haveTransferSender = true;
            } else if (memcmp(transferSender, sender, 6) != 0) {
                continue;
            }

            progressHandler(recvFileMessage.bytesSent, recvFileMessage.totalBytes, "Receiving...");

            if (!appendToFile(recvFileMessage)) {
                recvStatus = FAILED;
                Serial.println("Failed appending to file");
            }
            if (recvFileMessage.done) {
                Serial.println("Recv done");
                recvStatus = recvFileMessage.bytesSent == recvFileMessage.totalBytes ? SUCCESS : FAILED;
            }
        }

        delay(100);
    }

    delay(1000);

    if (recvStatus == SUCCESS) {
        drawMainBorderWithTitle("RECEIVE FILE");
        padprintln("");
        padprintln("File received: ");
        padprintln(recvFileName);
        padprintln("\n");
        padprintln("Press any key to leave");
        while (!check(AnyKeyPress)) vTaskDelay(50 / portTICK_PERIOD_MS);
        ;
    }
}

File FileSharing::selectFile() {
    String filename;
    FS *fs = &LittleFS;
    setupSdCard();
    if (sdcardMounted) {
        options = {
            {"SD Card",  [&]() { fs = &SD; }      },
            {"LittleFS", [&]() { fs = &LittleFS; }},
        };
        loopOptions(options);
    }
    filename = loopSD(*fs, true);

    File file = fs->open(filename, FILE_READ);
    return file;
}

bool FileSharing::appendToFile(FileSharing::Message fileMessage) {
    FS *fs;
    if (!getFsStorage(fs)) return false;

    if (recvFileName == "") createFilename(fs, fileMessage);

    File file = (*fs).open(recvFileName, FILE_APPEND);
    if (!file) return false;

    file.write((const uint8_t *)fileMessage.data, fileMessage.dataSize);
    file.close();

    return true;
}

void FileSharing::createFilename(FS *fs, FileSharing::Message fileMessage) {
    String messageFilename = String(fileMessage.filename);
    String messageFilepath = String(fileMessage.filepath);

    // The sender controls both strings: keep the file name a plain basename and refuse
    // path traversal, so a peer cannot plant files outside the folder it names.
    int slash = messageFilename.lastIndexOf('/');
    if (slash >= 0) messageFilename = messageFilename.substring(slash + 1);
    if (messageFilename.length() == 0 || messageFilename == ".." || messageFilepath.indexOf("..") >= 0) {
        Serial.println("Rejected unsafe received path");
        recvFileName = "";
        return;
    }
    // Everything received lands under /Received, whatever folder the sender names.
    messageFilepath = "/Received/" + messageFilepath;
    if (messageFilepath.length() > 1 && messageFilepath.endsWith("/"))
        messageFilepath.remove(messageFilepath.length() - 1);
    if (!messageFilepath.startsWith("/")) messageFilepath = "/" + messageFilepath;
    if (messageFilepath == "/") messageFilepath = "";

    String filename = messageFilename.substring(0, messageFilename.lastIndexOf("."));
    String ext = messageFilename.substring(messageFilename.lastIndexOf("."));

    Serial.println("Creating filename");
    Serial.print("Path: ");
    Serial.println(messageFilepath);
    Serial.print("Name: ");
    Serial.println(filename);
    Serial.print("Ext: ");
    Serial.println(ext);

    {
        // create every level: mkdir alone fails for /Received/a/b when /Received is missing
        String partial;
        int start = 1;
        while (start <= (int)messageFilepath.length()) {
            int e = messageFilepath.indexOf('/', start);
            if (e < 0) e = messageFilepath.length();
            partial = messageFilepath.substring(0, e);
            if (partial.length() > 1 && !(*fs).exists(partial)) (*fs).mkdir(partial);
            start = e + 1;
        }
    }
    if ((*fs).exists(messageFilepath + "/" + filename + ext)) {
        int i = 1;
        filename += "_";
        while ((*fs).exists(messageFilepath + "/" + filename + String(i) + ext)) i++;
        filename += String(i);
    }

    recvFileName = messageFilepath + "/" + filename + ext;
}
#elif !defined(LITE_VERSION)
// ESP-NOW file transfer is unavailable on ESP32-P4 (no esp_now_* API). Stub the entry
// points so the menus keep working and just tell the user it is unsupported here.
#include "file_sharing.h"
#include "core/display.h"

FileSharing::FileSharing() {}

void FileSharing::sendFile() { displayWarning("Not available on this device", true); }
void FileSharing::receiveFile() { displayWarning("Not available on this device", true); }
#endif
