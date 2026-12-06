# KeyMint Provisioning Tool

The `keymint_provisioning_tool` is a command-line utility used to provision attestation IDs, attestation keys, and UDS (Unique Device Secret) certificates to a KeyMint instance, specifically targeted for Security VMs.

## Overview

The tool communicates with the Trusty provisioning service via Binder. It supports operations for managing device identifiers (brand, model, serial, etc.) and cryptographic material required for KeyMint to function correctly in a virtualized environment.

## Building

The tool is written in Rust and can be built as part of the Android build system.

```bash
m keymint_provisioning_tool
```

The binary is installed to `system_ext/bin/keymint_provisioning_tool`.

## Usage

The tool uses subcommands for different provisioning tasks. You can see the full list of options by running:

```bash
keymint_provisioning_tool --help
```

### Subcommands

#### 1. Attestation IDs

Manage device identifiers used in attestation certificates.

*   **Get Attestation IDs:**
    ```bash
    keymint_provisioning_tool get-attestation-ids
    ```
*   **Set Attestation IDs:**
    If flags are omitted, the tool will attempt to read values from system properties (e.g., `ro.product.brand`).
    ```bash
    keymint_provisioning_tool set-attestation-ids \
        --brand "Google" \
        --device "shiba" \
        --serial "ABC12345"
    ```

#### 2. UDS Certificates

Manage UDS certificate chains stored on the host's persistent storage. These are typically stored in `/mnt/vendor/persist/uds_certs` as a CBOR map.

*   **Append UDS Certificates:**
    Merges certificates from an input CBOR file into the host's persistent storage.
    ```bash
    keymint_provisioning_tool append-uds-certs --target host --input_file /path/to/certs.cbor
    ```
*   **Get UDS Certificates:**
    Displays the current UDS certificates stored on the host.
    ```bash
    keymint_provisioning_tool get-uds-certs --target host
    ```

#### 3. Attestation Keys

Provision attestation keys and their corresponding certificate chains from an XML file.

*   **Set Attestation Keys:**
    ```bash
    keymint_provisioning_tool set-attestation-keys --input_file /path/to/keys.xml
    ```

## Data Formats

### Attestation Keys XML

The XML file used for `set-attestation-keys` should follow this structure:

```xml
<KeymasterAttestationKeys>
    <Key algorithm="rsa">
        <PrivateKey format="pem">
            -----BEGIN PRIVATE KEY-----
            ...
            -----END PRIVATE KEY-----
        </PrivateKey>
        <CertificateChain>
            <Certificate format="pem">
                -----BEGIN CERTIFICATE-----
                ...
                -----END CERTIFICATE-----
            </Certificate>
            <Certificate format="pem">...</Certificate>
        </CertificateChain>
    </Key>
</KeymasterAttestationKeys>
```

*   **Supported Algorithms:** `rsa`, `ecdsa`
*   **Supported Formats:** `pem`, `iecs`

### UDS Certificates CBOR

The UDS certificates are stored as a CBOR map where the key is the `signer_name` (text) and the value is a CBOR-encoded array of certificate bytes (DER).

## Service Dependencies

The tool interacts with the following services:
*   `android.os.IAccessor/IProvisioning/security_vm_keymint`: Used to establish the RPC connection.
*   `android.trusty.provisioning.IProvisioning/security_vm_keymint`: The internal Trusty provisioning interface.
