# Security policy

## Scope

Blood WebView2 embeds web content in a native application. Treat all web content, navigation targets, downloaded files and messages as untrusted.

## Reporting a vulnerability

Please do not publish exploitable details in a public issue. Contact the repository owner privately through GitHub's security advisory mechanism, if enabled, or request a private reporting channel.

## Design requirements

- Validate message origin and payload shape before dispatching application actions.
- Set message-size limits and avoid unbounded queues.
- Keep navigation and external protocol handling restrictive by default.
- Require explicit opt-in for powerful host-object exposure.
- Treat downloaded files and local content as untrusted.
- Do not expose filesystem or process capabilities to page scripts by default.
- Ensure event callbacks cannot outlive their owner.
- Ensure close/teardown prevents future callback entry.
- Never allow C++ exceptions to cross the C ABI.
- Keep WebView2 operations on the required UI thread.

## Supported versions

The project is pre-alpha. Supported Blood, Windows, SDK and WebView2 Runtime versions will be documented after M0.
