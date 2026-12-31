# ERPNext

## What it is

Frappe-based ERP with projects and time accounting (GPL-3.0). Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Adopt (P04, 0.3.1).** Carry a stable project reference through work and its billing handoff. Reports can relate the sale, project, task and recorded labor without duplicating the task.
- **Consider.** Distinguish draft time from submitted time. ERPNext freezes submitted rates and posts billed totals back to the timesheet when an invoice is submitted. For tam-giza, consider a dated export manifest with stable entry IDs and rate context where appropriate.

## Things to avoid

Reject a general ledger and parallel invoices in the project manager. A small-business job can be reconciled by matching the project and entry IDs at the bookkeeping boundary.

## Where to look

- [Order-to-project example](https://docs.frappe.io/erpnext/projects/introduction/getting-started)
- [Timesheet](https://docs.frappe.io/erpnext/timesheets)
- [Sales invoice from timesheet](https://docs.frappe.io/erpnext/sales-invoice-from-timesheet)
