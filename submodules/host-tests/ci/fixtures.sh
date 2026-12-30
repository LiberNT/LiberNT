#!/bin/sh
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Make the signatures t_timestamp_chain.c reads
# COPYRIGHT:   Copyright 2026 LiberNT
#
# usage: fixtures.sh <any PE file> <output directory>
# Every run makes new keys and keeps none of them, so replace all files together.
set -e
Image=$(realpath "$1")
Output=$(realpath "$2")
Work=$(mktemp -d)
cd "$Work"

# certificate <name> <issuer or self> <serial> <extension>...
certificate()
{
    Name=$1 Issuer=$2 Serial=$3
    shift 3
    printf '%s\n' "$@" > "$Name.ext"
    openssl genrsa -out "$Name.key" 2048
    openssl req -new -key "$Name.key" -subj "/CN=LiberNT test $Name" -out "$Name.csr"
    if [ "$Issuer" = self ]; then set -- -signkey "$Name.key"; else set -- -CA "$Issuer.crt" -CAkey "$Issuer.key"; fi
    openssl x509 -req -in "$Name.csr" "$@" -set_serial "$Serial" -sha256 -extfile "$Name.ext" \
        -not_before 20200101000000Z -not_after 20491231235959Z -out "$Name.crt"
}

Authority='basicConstraints=critical,CA:TRUE'
AuthorityUsage='keyUsage=critical,keyCertSign,cRLSign'
Leaf='keyUsage=critical,digitalSignature'
certificate root self 1 "$Authority" "$AuthorityUsage"
certificate code root 2 "$Leaf" extendedKeyUsage=codeSigning
certificate policy root 3 "$Authority" "$AuthorityUsage" certificatePolicies=2.999.1
certificate critical root 4 "$Authority" "$AuthorityUsage" certificatePolicies=critical,2.999.1
certificate constraint root 5 "$Authority" "$AuthorityUsage" policyConstraints=critical,requireExplicitPolicy:0
Serial=6
for Chain in policy critical constraint; do
    certificate "$Chain-time" "$Chain" $Serial "$Leaf" extendedKeyUsage=critical,timeStamping
    Serial=$((Serial + 1))
    cat "$Chain-time.crt" "$Chain.crt" > "$Chain.pem"
    osslsigncode sign -h sha256 -certs code.crt -key code.key -TSA-certs "$Chain.pem" -TSA-key "$Chain-time.key" \
        -TSA-time 1609459200 -in "$Image" -out "$Chain.signed"
    osslsigncode extract-signature -in "$Chain.signed" -out "$Chain.p7"
    cp "$Chain.p7" "$Output"
done
openssl x509 -in root.crt -outform DER -out "$Output/root.der"
rm -r "$Work"
