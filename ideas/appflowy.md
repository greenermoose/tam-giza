# AppFlowy

## What it is

Flutter and Rust workspace with an open-source client and a separate commercial self-host server line. The former open server repository is archived. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Consider.** Keep multiple layouts over the same workspace records. Use the local workflow as an independent acceptance test, including on a fresh offline install.
- **Consider.** Document the support and format implications of any separation between local software and remote collaboration.

## Things to avoid

Reject making local project access depend on a separately distributed server. A change in server distribution should have no bearing on opening the user's original files.

## Where to look

- [Client repository](https://github.com/AppFlowy-IO/AppFlowy)
- [Archived cloud repository and replacement notice](https://github.com/AppFlowy-IO/AppFlowy-Cloud)
