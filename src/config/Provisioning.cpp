#include "config/Provisioning.h"

#include "board/Board.h"
#include "config/AddressValidation.h"
#include "config/LoRaWANKeys.h"
#include "core/ConfigLimits.h"
#include "core/Deadline.h"
#include "core/DeviceInfo.h"
#include "core/ModbusAvailability.h"
#include "core/ModbusBuildFlag.h"
#include "core/ProvisioningTimeout.h"
#include "core/TransportFallback.h"

#include <Arduino.h>
#include <string.h>

namespace
{
    // Returned by waitForKey() when no input arrived within the timeout.
    // Never produced by a real keypress: only c > 0x20 is accepted there.
    constexpr char NO_KEY = '\0';

    void drainSerialInput()
    {
        while (Serial.available())
        {
            Serial.read();
        }
    }

    /**
     * Blocks until a printable character arrives, or returns NO_KEY after
     * ProvisioningTimeout::INPUT_TIMEOUT_MS with no input — a headless boot
     * (no serial terminal attached) must not hang here forever.
     */
    char waitForKey()
    {
        const uint32_t waitStart = millis();
        while (true)
        {
            if (Serial.available())
            {
                const int c = Serial.read();
                if (c > 0x20)
                {
                    return (char)c;
                }
            }
            if (ProvisioningTimeout::hasTimedOut(millis(), waitStart))
            {
                return NO_KEY;
            }
            delay(20);
        }
    }

    /**
     * Reads a decimal number terminated by Enter. Returns fallback if empty,
     * if ProvisioningTimeout::INPUT_TIMEOUT_MS elapses with no accepted
     * input, or once ProvisioningTimeout::HARD_CAP_MS elapses regardless.
     *
     * The timeout restarts only on an accepted character (a digit or a
     * terminator, per ProvisioningTimeout::isAcceptedInputChar) — an
     * operator typing slowly is still actively responding and must not be
     * cut off mid-entry — but never on anything else: a noisy or floating
     * RX line delivering junk bytes must not be able to hold setup() open
     * forever. HARD_CAP_MS bounds the call even under continuous accepted
     * input.
     */
    uint32_t readNumber(uint32_t fallback)
    {
        char buffer[16] = {0};
        uint8_t length = 0;
        ProvisioningTimeout::ActivityTimeout timeout(millis());

        while (true)
        {
            switch (ProvisioningTimeout::nextReadWaitStep(timeout, millis(), Serial.available()))
            {
            case ProvisioningTimeout::ReadWaitStep::TimedOut:
                return fallback;
            case ProvisioningTimeout::ReadWaitStep::Idle:
                delay(20);
                continue;
            case ProvisioningTimeout::ReadWaitStep::HasByte:
                break;
            }

            const int c = Serial.read();
            if (ProvisioningTimeout::isAcceptedInputChar(c))
            {
                timeout.noteActivity(millis());
            }

            if (c == '\r' || c == '\n')
            {
                if (length == 0)
                {
                    return fallback;
                }
                Serial.println();
                return (uint32_t)strtoul(buffer, nullptr, 10);
            }

            if (c >= '0' && c <= '9' && length < sizeof(buffer) - 1)
            {
                buffer[length++] = (char)c;
                Serial.write((char)c);
            }
        }
    }

    /**
     * Reads a line terminated by Enter. When `masked`, echoes asterisks so a
     * password is not left on screen or in a terminal scrollback.
     * An empty line leaves the current value untouched, and so does a
     * timeout: same activity window and hard cap as readNumber(), so an
     * operator who opens a credential prompt and walks away cannot hold
     * setup() open forever. A partially typed value is discarded.
     */
    bool readLine(char *out, size_t outSize, bool masked)
    {
        size_t length = 0;
        ProvisioningTimeout::ActivityTimeout timeout(millis());

        while (true)
        {
            switch (ProvisioningTimeout::nextReadWaitStep(timeout, millis(), Serial.available()))
            {
            case ProvisioningTimeout::ReadWaitStep::TimedOut:
                Serial.println("\n  Sin respuesta.");
                out[0] = '\0';
                return false;
            case ProvisioningTimeout::ReadWaitStep::Idle:
                delay(20);
                continue;
            case ProvisioningTimeout::ReadWaitStep::HasByte:
                break;
            }

            const int c = Serial.read();
            if (ProvisioningTimeout::isAcceptedLineChar(c))
            {
                timeout.noteActivity(millis());
            }

            if (c == '\r' || c == '\n')
            {
                Serial.println();
                out[length] = '\0';
                return length > 0;
            }

            // Backspace and delete.
            if ((c == 8 || c == 127) && length > 0)
            {
                length--;
                Serial.print("\b \b");
                continue;
            }

            if (c >= 0x20 && c < 0x7F && length < outSize - 1)
            {
                out[length++] = (char)c;
                Serial.write(masked ? '*' : (char)c);
            }
        }
    }

    void editCredential(DeviceConfig &config, const char *key,
                        const char *label, bool masked)
    {
        char buffer[CREDENTIAL_MAX_LENGTH];

        Serial.printf("\n\n  %s (Enter = sin cambios): ", label);

        if (readLine(buffer, sizeof(buffer), masked))
        {
            config.setCredential(key, buffer);
            Serial.printf("  %s actualizado.\n", label);
        }
        else
        {
            Serial.println("  Sin cambios.");
        }
    }

    /** Renders a credential without revealing a secret. */
    void printCredential(const DeviceConfig &config, const char *key,
                         const char *label, bool masked)
    {
        char buffer[CREDENTIAL_MAX_LENGTH];
        config.credential(key, buffer, sizeof(buffer), nullptr);

        if (buffer[0] == '\0')
        {
            Serial.printf(" %s <sin configurar>\n", label);
        }
        else if (masked)
        {
            Serial.printf(" %s ********\n", label);
        }
        else
        {
            Serial.printf(" %s %s\n", label, buffer);
        }
    }

    void printLoRaWANSettings(const DeviceConfig &config)
    {
        printCredential(config, CredentialKey::LoraDevEui, " i) LoRaWAN DevEUI .........", false);
        printCredential(config, CredentialKey::LoraJoinEui, " j) LoRaWAN JoinEUI ........", false);
        printCredential(config, CredentialKey::LoraAppKey, " k) LoRaWAN AppKey .........", true);
    }

    void editLoRaWANKey(DeviceConfig &config, const char *key, const char *label, size_t byteCount,
                        bool masked)
    {
        char buffer[CREDENTIAL_MAX_LENGTH];
        Serial.printf("\n\n  %s, %u digitos hexadecimales (Enter = sin cambios): ", label,
                      (unsigned)(byteCount * 2));
        if (!readLine(buffer, sizeof(buffer), masked))
        {
            Serial.println("  Sin cambios.");
            return;
        }
        if (!LoRaWANKeys::isHex(buffer, byteCount))
        {
            Serial.println("  No es valido (largo o caracteres), sin cambios.");
            return;
        }
        config.setCredential(key, buffer);
        Serial.printf("  %s actualizado.\n", label);
    }

    /** @return true when `choice` was one of the LoRaWAN entries. */
    bool handleLoRaWANChoice(DeviceConfig &config, char choice)
    {
        switch (choice)
        {
        case 'i':
        case 'I':
            editLoRaWANKey(config, CredentialKey::LoraDevEui, "DevEUI", LoRaWANKeys::EUI_BYTES,
                           false);
            return true;
        case 'j':
        case 'J':
            editLoRaWANKey(config, CredentialKey::LoraJoinEui, "JoinEUI", LoRaWANKeys::EUI_BYTES,
                           false);
            return true;
        case 'k':
        case 'K':
            editLoRaWANKey(config, CredentialKey::LoraAppKey, "AppKey", LoRaWANKeys::APP_KEY_BYTES,
                           true);
            return true;
        default:
            return false;
        }
    }

    void selectLoRaWAN(DeviceConfig &config)
    {
        config.setTransport(TransportKind::LORAWAN);
        Serial.println("  Conectá la antena ANTES de arrancar: sin ella se puede dañar la radio.");
        if (config.transmitIntervalMs() < ConfigLimits::LORAWAN_TRANSMIT_MIN_MS)
        {
            config.setTransmitIntervalMs(ConfigLimits::LORAWAN_TRANSMIT_DEFAULT_MS);
            Serial.println(
                "  Intervalo de envio -> 300000 ms (5 min), por ser una red compartida.");
        }
    }

    void editTransmitInterval(DeviceConfig &config)
    {
        Serial.print("\n\n  Intervalo de envio en ms (Enter = sin cambios): ");
        const uint32_t requested = readNumber(config.transmitIntervalMs());
        if (config.transport() == TransportKind::LORAWAN &&
            requested < ConfigLimits::LORAWAN_TRANSMIT_MIN_MS)
        {
            Serial.printf("\n  Con LoRaWAN el minimo es %lu ms, sin cambios.\n",
                          (unsigned long)ConfigLimits::LORAWAN_TRANSMIT_MIN_MS);
            return;
        }
        config.setTransmitIntervalMs(requested);
    }

#if DL_ENABLE_MODBUS
    /** Renders a stored address, or what an empty one means. */
    void printAddress(const DeviceConfig &config, const char *key, const char *label,
                      const char *emptyText)
    {
        char buffer[CREDENTIAL_MAX_LENGTH];
        config.credential(key, buffer, sizeof(buffer), nullptr);
        Serial.printf(" %s %s\n", label, buffer[0] != '\0' ? buffer : emptyText);
    }

    void printNetworkSettings(const DeviceConfig &config)
    {
        printAddress(config, NetworkKey::MeterIp, " d) Medidor IP .............",
                     "<sin configurar>");
        Serial.printf("  e) Medidor puerto ......... %u\n", (unsigned)config.meterPort());
        printAddress(config, NetworkKey::EthIp, " f) W5500 IP fija ..........", "DHCP");
        printAddress(config, NetworkKey::EthMask, " g) W5500 mascara ..........", "-");
        printAddress(config, NetworkKey::EthGateway, " h) W5500 gateway ..........", "ninguno");
    }

    /**
     * Reads an IPv4 address for `label`, accepted only when valid for `role`
     * (see AddressValidation::AddressRole); "-" clears an optional value.
     * @return true with `out` holding the new text ("" when cleared).
     */
    bool readAddressInput(const char *label, AddressValidation::AddressRole role, bool isOptional,
                          char *out, size_t outSize)
    {
        Serial.printf("\n\n  %s (Enter = sin cambios%s): ", label,
                      isOptional ? ", - = borrar" : "");
        if (!readLine(out, outSize, false))
        {
            Serial.println("  Sin cambios.");
            return false;
        }
        if (isOptional && strcmp(out, "-") == 0)
        {
            out[0] = '\0';
            return true;
        }
        uint8_t octets[4];
        if (!AddressValidation::parseAddress(out, role, octets))
        {
            Serial.printf("  \"%s\" no es valido, sin cambios.\n", out);
            return false;
        }
        return true;
    }

    void editMeterIp(DeviceConfig &config)
    {
        char value[CREDENTIAL_MAX_LENGTH];
        if (readAddressInput("IP del medidor", AddressValidation::AddressRole::HOST, false, value,
                             sizeof(value)))
        {
            config.setCredential(NetworkKey::MeterIp, value);
            Serial.println("  IP del medidor actualizada.");
        }
    }

    /** One field of the W5500 static address set. */
    enum class EthernetField : uint8_t
    {
        IP,
        MASK,
        GATEWAY,
    };

    /** The three stored fields, edited together so they are checked as one set. */
    struct EthernetAddress
    {
        char ip[CREDENTIAL_MAX_LENGTH];
        char mask[CREDENTIAL_MAX_LENGTH];
        char gateway[CREDENTIAL_MAX_LENGTH];
    };

    const char *ethernetFieldLabel(EthernetField field)
    {
        switch (field)
        {
        case EthernetField::IP:
            return "IP fija del W5500";
        case EthernetField::MASK:
            return "Mascara del W5500";
        case EthernetField::GATEWAY:
            return "Gateway del W5500";
        }
        return "W5500";
    }

    AddressValidation::AddressRole ethernetFieldRole(EthernetField field)
    {
        switch (field)
        {
        case EthernetField::IP:
            return AddressValidation::AddressRole::HOST;
        case EthernetField::MASK:
            return AddressValidation::AddressRole::MASK;
        case EthernetField::GATEWAY:
            return AddressValidation::AddressRole::GATEWAY;
        }
        return AddressValidation::AddressRole::HOST;
    }

    char *ethernetFieldText(EthernetAddress &address, EthernetField field)
    {
        switch (field)
        {
        case EthernetField::IP:
            return address.ip;
        case EthernetField::MASK:
            return address.mask;
        case EthernetField::GATEWAY:
            return address.gateway;
        }
        return address.ip;
    }

    /**
     * Edits one field of the W5500 static address set. A change that would
     * leave a static IP without a usable mask is refused, because the board
     * would then have no address at all on a direct cable.
     */
    void editEthernetField(DeviceConfig &config, EthernetField field)
    {
        EthernetAddress address;
        config.credential(NetworkKey::EthIp, address.ip, sizeof(address.ip), nullptr);
        config.credential(NetworkKey::EthMask, address.mask, sizeof(address.mask), nullptr);
        config.credential(NetworkKey::EthGateway, address.gateway, sizeof(address.gateway),
                          nullptr);

        const char *label = ethernetFieldLabel(field);
        if (!readAddressInput(label, ethernetFieldRole(field), true,
                              ethernetFieldText(address, field), CREDENTIAL_MAX_LENGTH))
        {
            return;
        }

        using AddressValidation::StaticAddress;
        StaticAddress result =
            AddressValidation::checkStaticAddress(address.ip, address.mask, address.gateway);
        if (field == EthernetField::IP && result == StaticAddress::MISSING_MASK &&
            readAddressInput("Mascara del W5500 (obligatoria con IP fija)",
                             AddressValidation::AddressRole::MASK, false, address.mask,
                             sizeof(address.mask)))
        {
            result =
                AddressValidation::checkStaticAddress(address.ip, address.mask, address.gateway);
        }
        if (result != StaticAddress::VALID && result != StaticAddress::DHCP)
        {
            Serial.printf("  No se guarda: %s.\n",
                          AddressValidation::describeStaticAddress(result));
            return;
        }
        config.setCredential(NetworkKey::EthIp, address.ip);
        config.setCredential(NetworkKey::EthMask, address.mask);
        config.setCredential(NetworkKey::EthGateway, address.gateway);
        Serial.printf("  %s actualizado (%s).\n", label,
                      AddressValidation::describeStaticAddress(result));
    }

    void editMeterPort(DeviceConfig &config)
    {
        char buffer[8];
        Serial.print("\n\n  Puerto del medidor, 1-65535 (Enter = sin cambios): ");
        uint16_t port = 0;
        if (!readLine(buffer, sizeof(buffer), false))
        {
            Serial.println("  Sin cambios.");
            return;
        }
        if (!AddressValidation::parsePort(buffer, &port))
        {
            Serial.printf("  \"%s\" no es valido, sin cambios.\n", buffer);
            return;
        }
        config.setMeterPort(port);
        Serial.printf("  Puerto del medidor -> %u\n", (unsigned)port);
    }

    /** @return true when `choice` was one of the network entries. */
    bool handleNetworkChoice(DeviceConfig &config, char choice)
    {
        switch (choice)
        {
        case 'd':
        case 'D':
            editMeterIp(config);
            return true;
        case 'e':
        case 'E':
            editMeterPort(config);
            return true;
        case 'f':
        case 'F':
            editEthernetField(config, EthernetField::IP);
            return true;
        case 'g':
        case 'G':
            editEthernetField(config, EthernetField::MASK);
            return true;
        case 'h':
        case 'H':
            editEthernetField(config, EthernetField::GATEWAY);
            return true;
        default:
            return false;
        }
    }
#endif

    void printMenu(const DeviceConfig &config)
    {
        Serial.println("\n========================================");
        Serial.println(" SETUP — Configuración del datalogger");
        Serial.println("========================================");
        Serial.printf(" Device ID: %s\n\n", DeviceInfo::deviceId());

        Serial.printf(" 1) Transporte ............. %s\n",
                      transportName(config.transport()));
        Serial.printf(" 2) BMP280 (presion/temp) .. %s\n",
                      config.isSensorEnabled(SensorKey::BMP280) ? "SI" : "no");
        Serial.printf(" 3) DHT22 (temp/humedad) ... %s\n",
                      config.isSensorEnabled(SensorKey::DHT22) ? "SI" : "no");
#if DL_ENABLE_MODBUS
        Serial.printf(" 4) Medidor Modbus ......... %s\n",
                      config.isSensorEnabled(SensorKey::MODBUS_METER) ? "SI" : "no");
#else
        if (ModbusAvailability::isConfiguredButExcluded(
                false, config.isSensorEnabled(SensorKey::MODBUS_METER)))
        {
            Serial.println(" 4) Medidor Modbus ......... configurado, pero excluido de este build");
        }
        else
        {
            Serial.println(" 4) Medidor Modbus ......... deshabilitado en este build");
        }
#endif
        Serial.printf(" 5) Intervalo de muestreo .. %lu ms\n",
                      (unsigned long)config.samplingIntervalMs());
        Serial.printf(" 6) Intervalo de envio ..... %lu ms\n",
                      (unsigned long)config.transmitIntervalMs());
        printCredential(config, CredentialKey::WifiSsid,
                        " 7) WiFi SSID ..............", false);
        printCredential(config, CredentialKey::WifiPassword,
                        " 8) WiFi password ..........", true);
        printCredential(config, CredentialKey::MqttHost,
                        " a) MQTT host ..............", false);
        printCredential(config, CredentialKey::MqttUser,
                        " b) MQTT usuario ...........", false);
        printCredential(config, CredentialKey::MqttPassword,
                        " c) MQTT password ..........", true);
#if DL_ENABLE_MODBUS
        printNetworkSettings(config);
#endif
        if (Board::uplinkRadio() != nullptr)
        {
            printLoRaWANSettings(config);
        }

        Serial.println("\n 9) Reset de fabrica");
        Serial.println(" 0) Guardar y arrancar");
        Serial.print("\n Opcion: ");
    }

    void chooseTransport(DeviceConfig &config)
    {
        Serial.println("\n\n --- Transporte ---");
        Serial.println("  1) WiFi + MQTT");
        Serial.println("  2) LoRaWAN");
        Serial.print("  Opcion: ");

        const char key = waitForKey();

        if (key == '1')
        {
            Serial.println(key);
            config.setTransport(TransportKind::WIFI_MQTT);
        }
        else if (key == '2')
        {
            Serial.println(key);
            selectLoRaWAN(config);
        }
        else if (key == NO_KEY)
        {
            // No input within the timeout: only a still-UNSET transport
            // gets the WiFi+MQTT default, so a headless boot with no
            // transport chosen yet does not spin in runIfNeeded's "must
            // pick a transport" loop — but a repeated timeout must not
            // silently override an operator's earlier explicit choice
            // (e.g. LoRaWAN).
            const bool wasUnset = config.transport() == TransportKind::UNSET;
            config.setTransport(TransportFallback::resolveAfterTimeout(
                config.transport(), TransportKind::UNSET, TransportKind::WIFI_MQTT));
            if (wasUnset)
            {
                Serial.println("  Sin respuesta - se usa WiFi + MQTT por defecto.");
            }
            else
            {
                Serial.printf("  Sin respuesta - se mantiene %s.\n",
                              transportName(config.transport()));
            }
        }
        else
        {
            Serial.println(key);
            Serial.println("  Opcion invalida, sin cambios.");
        }
    }

    void toggleSensor(DeviceConfig &config, const char *sensorKey, const char *label)
    {
        const bool next = !config.isSensorEnabled(sensorKey);
        config.setSensorEnabled(sensorKey, next);
        Serial.printf("\n  %s -> %s\n", label, next ? "instalado" : "no instalado");
    }

    /** @return true when the operator asked to leave the menu. */
    bool handleChoice(DeviceConfig &config, char choice)
    {
        switch (choice)
        {
        case '1':
            chooseTransport(config);
            return false;
        case '2':
            toggleSensor(config, SensorKey::BMP280, "BMP280");
            return false;
        case '3':
            toggleSensor(config, SensorKey::DHT22, "DHT22");
            return false;
        case '4':
#if DL_ENABLE_MODBUS
            toggleSensor(config, SensorKey::MODBUS_METER, "Medidor Modbus");
#else
            Serial.println("\n  Medidor Modbus deshabilitado en este build.");
#endif
            return false;

        case '5': {
            Serial.print("\n\n  Intervalo de muestreo en ms (Enter = sin cambios): ");
            const uint32_t requested = readNumber(config.samplingIntervalMs());
            if (ConfigLimits::isValidSamplingIntervalMs(requested))
            {
                config.setSamplingIntervalMs(requested);
            }
            else
            {
                Serial.printf("\n  Fuera de rango (%lu..%lu ms), sin cambios.\n",
                              (unsigned long)ConfigLimits::SAMPLING_INTERVAL_MIN_MS,
                              (unsigned long)ConfigLimits::SAMPLING_INTERVAL_MAX_MS);
            }
            return false;
        }

        case '6':
            editTransmitInterval(config);
            return false;

        case '7':
            editCredential(config, CredentialKey::WifiSsid, "WiFi SSID", false);
            return false;
        case '8':
            editCredential(config, CredentialKey::WifiPassword, "WiFi password", true);
            return false;
        case 'a':
        case 'A':
            editCredential(config, CredentialKey::MqttHost, "MQTT host", false);
            return false;
        case 'b':
        case 'B':
            editCredential(config, CredentialKey::MqttUser, "MQTT usuario", false);
            return false;
        case 'c':
        case 'C':
            editCredential(config, CredentialKey::MqttPassword, "MQTT password", true);
            return false;

        case '9':
            config.factoryReset();
            Serial.println("  Reiniciando...");
            delay(500);
            ESP.restart();
            return true;

        case '0':
            return true;

        default:
#if DL_ENABLE_MODBUS
            if (handleNetworkChoice(config, choice))
            {
                return false;
            }
#endif
            if (Board::uplinkRadio() != nullptr && handleLoRaWANChoice(config, choice))
            {
                return false;
            }
            Serial.println("\n  Opcion invalida.");
            return false;
        }
    }

    /**
     * @return true once a host is reading the console. On native USB (XIAO)
     *         that does not mean a terminal is open: the PC drains the port on
     *         its own. On a UART bridge (ESP32 DevKit) it is true at once.
     */
    bool waitForConsole()
    {
        const uint32_t waitStart = millis();
        while (ProvisioningTimeout::isWaitingForConsole((bool)Serial, millis(), waitStart))
        {
            delay(50);
        }
        return (bool)Serial;
    }

    void printReopenPrompt(uint32_t remainingMs)
    {
        Serial.printf("\n[Setup] Enviá cualquier tecla en %lu s para abrir la configuración...\n",
                      (unsigned long)((remainingMs + 999) / 1000));
    }

    bool operatorRequestedMenu()
    {
        const uint32_t windowStart = millis();
        uint32_t lastPrompt = windowStart;
        printReopenPrompt(Provisioning::REOPEN_WINDOW_MS);

        while (true)
        {
            const uint32_t now = millis();
            if (Deadline::hasElapsed(now, windowStart, Provisioning::REOPEN_WINDOW_MS))
            {
                return false;
            }
            // Repeated because a terminal that connects late has missed the earlier ones.
            if (Provisioning::REPEATS_PROMPT && ProvisioningTimeout::isPromptDue(now, lastPrompt))
            {
                lastPrompt = now;
                printReopenPrompt(Provisioning::REOPEN_WINDOW_MS - (now - windowStart));
            }
            if (Serial.available())
            {
                drainSerialInput();
                return true;
            }
            delay(50);
        }
    }
}

void Provisioning::runIfNeeded(DeviceConfig &config)
{
    const bool firstBoot = !config.isProvisioned();
    const bool hasConsole = waitForConsole();

    if (firstBoot)
    {
        Serial.println("\n[Setup] Dispositivo sin configurar. Iniciando setup.");
    }
    // Without a host nobody can press a key, so the window would only delay boot.
    else if (!hasConsole || !operatorRequestedMenu())
    {
        Serial.printf("[Setup] Config vigente: transporte=%s, muestreo=%lu ms, envio=%lu ms\n",
                      transportName(config.transport()),
                      (unsigned long)config.samplingIntervalMs(),
                      (unsigned long)config.transmitIntervalMs());
        return;
    }

    runMenu(config);
}

bool Provisioning::isMenuRequested()
{
    if (!HAS_MENU_KEY)
    {
        return false;
    }
    while (Serial.available())
    {
        if (ProvisioningTimeout::isMenuKey(Serial.read()))
        {
            return true;
        }
    }
    return false;
}

void Provisioning::runMenu(DeviceConfig &config)
{
    drainSerialInput();

    // Every individual wait already bounds itself (waitForKey()'s window is
    // fixed from when it starts; readNumber()'s activity window is capped by
    // HARD_CAP_MS), but the menu loop below has no bound of its own: a
    // stream of quick, valid keypresses could keep reopening the menu
    // forever. The session cap ends the whole session regardless.
    const uint32_t sessionStartMs = millis();
    const auto isSessionOver = [sessionStartMs]() {
        return Deadline::hasElapsed(millis(), sessionStartMs, ProvisioningTimeout::HARD_CAP_MS);
    };

    while (true)
    {
        if (isSessionOver())
        {
            Serial.println("\n[Setup] Tiempo maximo de setup agotado - se continua con la "
                           "configuracion actual.");
            break;
        }

        printMenu(config);
        const char choice = waitForKey();

        if (choice == NO_KEY)
        {
            // Headless boot or an operator who walked away: stop prompting
            // and continue with whatever configuration already exists
            // (seeded defaults on a first boot) instead of hanging here.
            Serial.println("\n[Setup] Sin respuesta - se continua con la configuracion actual.");
            break;
        }

        Serial.println(choice);

        if (handleChoice(config, choice))
        {
            break;
        }
    }

    // Refuse to leave setup without a transport: every later stage assumes one.
    while (config.transport() == TransportKind::UNSET)
    {
        if (isSessionOver())
        {
            Serial.println(
                "\n[Setup] Tiempo maximo de setup agotado - se usa WiFi + MQTT por defecto.");
            config.setTransport(TransportKind::WIFI_MQTT);
            break;
        }
        Serial.println("\n[Setup] Falta elegir el transporte antes de continuar.");
        chooseTransport(config);
    }

    config.setProvisioned(true);
    Serial.printf("\n[Setup] Guardado. Transporte: %s\n",
                  transportName(config.transport()));
}
