/*
 * Copyright (c) 2024 Analog Devices, Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __CERT_H__
#define __CERT_H__

/* The CA certficate of the MQTT broker should be included here
 *  The certificate can either be in DER or PEM format.
 *  A DER certificate can be converted to a byte array using
 *  "cat ca.crt | sed -e '1d;$d' | base64 -d |xxd -i"
 *  If using a PEM certifificate, each line should be wrapped in "\r\n"
 */

/* CA certificate for pi5 broker*/
static const unsigned char ca_certificate[] = "-----BEGIN CERTIFICATE-----\r\n"
"MIIDDTCCAfWgAwIBAgIUGUhBxnIom0EXdTapSO0jhNAtZZAwDQYJKoZIhvcNAQEL\r\n"
"BQAwFjEUMBIGA1UEAwwLU2t5R3VhcmQtQ0EwHhcNMjYwNTIyMDIxOTE5WhcNMzYw\r\n"
"NTE5MDIxOTE5WjAWMRQwEgYDVQQDDAtTa3lHdWFyZC1DQTCCASIwDQYJKoZIhvcN\r\n"
"AQEBBQADggEPADCCAQoCggEBANBXW3fIxV52FSCnvehMg1fAXVmBYF1H0rkxNa1Y\r\n"
"H7xJxAA1A1loZPFANAcCbUhEHAhCAd6wpqGbaChi73RcJrZWM6cKZ2h4RJP0yhKg\r\n"
"LftbMcP5llaRwzEQYNWDMUDj+tR5KtkCQOAjDa+c23FarUdekoqsfySbSGmPRZNH\r\n"
"MWrjDd/aSyC7JkbUU71D0uGrCt+BJTph21nk69Yda6SGqRWdaeP8EJ7/CajctPz8\r\n"
"H0qdVNApKSkujL0BCebHt/b7v32l3cwna8O3/VpVRHU6rjqjC2qbjkh+o+FyUX/O\r\n"
"qlJDBaE3PWaEF8Dac5Kw6XkuVpv15msYaVbAJlcpQhKskscCAwEAAaNTMFEwHQYD\r\n"
"VR0OBBYEFM3zvz13l1/2NrUU0I0bJhWZf1BFMB8GA1UdIwQYMBaAFM3zvz13l1/2\r\n"
"NrUU0I0bJhWZf1BFMA8GA1UdEwEB/wQFMAMBAf8wDQYJKoZIhvcNAQELBQADggEB\r\n"
"AAh+GtufrIwYBEmowbifWFyE4MgO88yp3VCA54XVyw4Kjku0HeowjkEG2Dml/cus\r\n"
"L6CgK7LlPEDu0AZ0J7gT458fYNZfTzXZB7MABMaacp1DLkmqQrSVusYyFkC+J3Dk\r\n"
"SPTOPop7AvMHWLqJzDtLUVyONwQOWaT1tUluPsTHEQygDsBRgMShagK0SJCyHjtO\r\n"
"Xcmih9Z/DnlADCxi9Rkpn1BmwYmJwLcyhn2S6wOr12Mf5adc0mAfMbIh8JmLWoY4\r\n"
"Twrei9ppHeXNJqHWO1gbxJNI+ZyosKDvs9fTkpT7uFnmGN4ah/V5O78uBMKm6FF5\r\n"
"zkfPBMjXrADnXWN5LZyFkFk=\r\n"
"-----END CERTIFICATE-----\r\n";

#endif /* __CERT_H__ */