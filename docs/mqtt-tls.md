# MQTT over TLS

Off by default. When it is on, the broker's certificate is always checked;
there is no "encrypted but unchecked" mode. A device that cannot check it does
not connect and never falls back to plain MQTT.

## Switch it on

Setup > MQTT: switch on "Encryption (TLS)", then paste or load the CA
certificate into the field that appears below it. Save stores both; the trash
button marks a stored certificate for removal with the next Save.

Over REST:

1. Store the CA certificate that signed the broker's certificate (for a
   self-signed broker: that certificate itself):

   `PUT /api/config/mqtt/ca` with `{"pem":"-----BEGIN CERTIFICATE-----\n..."}`
   answers `{"set":true,"bytes":1234,"public":false}`. An empty `pem` removes it. `GET` tells
   only whether one is stored. `public`: this firmware also trusts the public
   CAs as long as none is stored.
2. `PUT /api/config/mqtt` with `{"tls":true,"port":8883}`. The web UI
   moves the port with the switch, REST does not.

The client reconnects after either change.

## What the broker needs

- The certificate must name the address entered as `host`: a DNS name, or an
  `IP Address` entry in `subjectAltName` if the broker is entered by IP.
- Expiry dates are not checked (`MBEDTLS_HAVE_TIME_DATE` is off): the device
  may start before it knows the time.
- At most 3584 characters of PEM. Private keys and cut-off files are refused.

## Build settings

```
CONFIG_MQTT_TRANSPORT_SSL=y
CONFIG_MBEDTLS_DYNAMIC_BUFFER=y
CONFIG_MBEDTLS_DYNAMIC_FREE_CONFIG_DATA=y
CONFIG_MBEDTLS_DYNAMIC_FREE_CA_CERT=y
CONFIG_MBEDTLS_CERTIFICATE_BUNDLE=n
```

PlatformIO applies `sdkconfig.defaults` only to options that the generated
`sdkconfig.<env>` does not have yet: delete that file after adding the lines. A
build without them stops with an error.

With `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE=y` a broker is checked against the
public CAs whenever no own certificate is stored. `e4m-hvac` needs the bundle
for its outdoor source; the others save about 70 KB without it.

## When it does not connect

The log shows `TLS error` and `certificate flags`: 8 = signed by another CA,
4 = the name does not match `host`. `no CA certificate to check the broker
against` means step 1 is missing.

## Status

Host tests cover the settings, the route, the PEM check and the reconnect
rules. The connection itself compiles for the ESP32-C3 and the ESP32-S3 but **has not
run against a broker yet**. Before relying on it, try on one device: the right CA
(connects), another CA (refused), a wrong host name (refused), no CA (refused),
and the free heap during the handshake.
