#include "board/Board.h"

#include "BoardPins.h"
#include "config/AddressValidation.h"
#include "config/DeviceConfig.h"
#include "modbus/ModbusTcpLink.h"
#include "transport/Sx1262UplinkRadio.h"

// Core 3 only: ETH and the Network manager stay in this file so shared code
// keeps building on the esp32dev's core 2.
#include <ETH.h>
#include <Network.h>
#include <NetworkClient.h>
#include <WiFi.h>

namespace
{
    /** The W5500 can carry the meter connection: link up and an address (DHCP or static). */
    bool isEthernetReady()
    {
        return ETH.linkUp() && ETH.hasIP();
    }

    // The meter's TCP socket. Client::connect() has no timeout argument, so the
    // link's connect budget is set here, where the concrete client is known.
    NetworkClient meterClient;
    ModbusTcpLink meterLink(meterClient, isEthernetReady);

    bool hasLoggedNetworkState = false;

    // Runs on the network event task: log only, never block. Readiness is read
    // from the interface itself (isEthernetReady), not tracked from events.
    void onNetworkEvent(arduino_event_id_t event, arduino_event_info_t)
    {
        switch (event)
        {
        case ARDUINO_EVENT_ETH_START:
            Serial.println("[ETH] W5500 iniciado.");
            break;
        case ARDUINO_EVENT_ETH_CONNECTED:
            Serial.println("[ETH] Cable conectado (link up).");
            break;
        case ARDUINO_EVENT_ETH_GOT_IP:
            Serial.printf("[ETH] IP %s\n", ETH.localIP().toString().c_str());
            break;
        case ARDUINO_EVENT_ETH_LOST_IP:
            // The cable may still be in: a DHCP lease that expired, not a link down.
            Serial.println("[ETH] IP perdida (el cable sigue conectado).");
            break;
        case ARDUINO_EVENT_ETH_DISCONNECTED:
            Serial.println("[ETH] Cable desconectado (link down).");
            break;
        case ARDUINO_EVENT_ETH_STOP:
            Serial.println("[ETH] W5500 detenido.");
            break;
        default:
            break;
        }
    }

    /** @return true when `key` holds a valid dotted quad; `out` is set only then. */
    bool readAddress(const DeviceConfig &config, const char *key, IPAddress &out)
    {
        char text[CREDENTIAL_MAX_LENGTH];
        config.credential(key, text, sizeof(text), nullptr);
        uint8_t octets[4];
        if (!AddressValidation::parseIpv4(text, octets))
        {
            return false;
        }
        out = IPAddress(octets[0], octets[1], octets[2], octets[3]);
        return true;
    }

    /** Checks the stored W5500 static address set as provisioning would. */
    AddressValidation::StaticAddress checkStoredAddress(const DeviceConfig &config)
    {
        char ip[CREDENTIAL_MAX_LENGTH];
        char mask[CREDENTIAL_MAX_LENGTH];
        char gateway[CREDENTIAL_MAX_LENGTH];
        config.credential(NetworkKey::EthIp, ip, sizeof(ip), nullptr);
        config.credential(NetworkKey::EthMask, mask, sizeof(mask), nullptr);
        config.credential(NetworkKey::EthGateway, gateway, sizeof(gateway), nullptr);
        return AddressValidation::checkStaticAddress(ip, mask, gateway);
    }

    /** Static IP (the bench test puts the W5500 on its own subnet); only for a VALID set. */
    void applyStaticAddress(const DeviceConfig &config)
    {
        IPAddress address;
        IPAddress mask;
        IPAddress gateway; // 0.0.0.0 when unset: a direct cable needs none
        readAddress(config, NetworkKey::EthIp, address);
        readAddress(config, NetworkKey::EthMask, mask);
        readAddress(config, NetworkKey::EthGateway, gateway);
        ETH.config(address, gateway, mask);
        Serial.printf("[ETH] IP fija %s / %s, gateway %s\n", address.toString().c_str(),
                      mask.toString().c_str(), gateway.toString().c_str());
    }

    void configureMeterLink(const DeviceConfig &config)
    {
        IPAddress meter;
        if (!readAddress(config, NetworkKey::MeterIp, meter))
        {
            return; // the link's begin() reports the missing address
        }
        meterLink.setServer(meter, config.meterPort());
    }
}

const char *Board::name()
{
    return BOARD_NAME;
}

// No SD card on this board yet (GPIO 44 is kept free for its CS).
IHistoryLog *Board::historyLog()
{
    return nullptr;
}

bool Board::beginNetwork(const DeviceConfig &config)
{
    meterClient.setConnectionTimeout(ModbusTcpLink::CONNECT_TIMEOUT_MS);
    configureMeterLink(config);

    // A static IP with a broken mask or gateway would otherwise end up on DHCP,
    // which on a direct cable never answers: refuse loudly instead.
    const AddressValidation::StaticAddress address = checkStoredAddress(config);
    const bool isStatic = address == AddressValidation::StaticAddress::VALID;
    if (!isStatic && address != AddressValidation::StaticAddress::DHCP)
    {
        Serial.printf("[ETH] ERROR: IP fija del W5500 incompleta: %s. W5500 sin iniciar; "
                      "corregilo en el setup.\n",
                      AddressValidation::describeStaticAddress(address));
        return false;
    }

    Network.onEvent(onNetworkEvent);
    // W5500 on SPI3 without INT (polling), so GPIO 44 stays free. This is the
    // spi_host_device_t overload proven in experiments/w5500_test; the
    // SPIClass& one drives the bus through a different driver path.
    if (!ETH.begin(ETH_PHY_W5500, 1, ETH_CS_PIN, ETH_INT_PIN, ETH_RST_PIN, SPI3_HOST, ETH_SCK_PIN,
                   ETH_MISO_PIN, ETH_MOSI_PIN))
    {
        Serial.println("[ETH] ERROR: el W5500 no inicio. Revisar cableado y alimentacion.");
        return false;
    }
    if (isStatic)
    {
        applyStaticAddress(config);
    }
    else
    {
        Serial.println("[ETH] Modo DHCP: esperando IP...");
    }
    return true;
}

IModbusLink *Board::modbusLink()
{
    return &meterLink;
}

IUplinkRadio *Board::uplinkRadio()
{
    static Sx1262UplinkRadio radio;
    return &radio;
}

void Board::logNetworkState()
{
    if (hasLoggedNetworkState || !isEthernetReady() || !WiFi.isConnected())
    {
        return;
    }
    hasLoggedNetworkState = true;

    // WiFi outranks ETH as the default route, so MQTT leaves over WiFi while
    // the meter is reached on its own subnet over the W5500.
    NetworkInterface *defaultInterface = Network.getDefaultInterface();
    Serial.printf("[Red] Interfaz por defecto: %s | ETH %s (medidor) | WiFi %s (MQTT)\n",
                  defaultInterface != nullptr ? defaultInterface->desc() : "ninguna",
                  ETH.localIP().toString().c_str(), WiFi.localIP().toString().c_str());
}
