# anvil

## Rivet

All anvil tickets live in Rivet. Every agent uses its own handle and credentials, given in its agent file, with the credentials file prefixed inline on every `rivet` command. Never use another agent's credentials.

### Decisions and questions for David: use `rivet ask`
Never leave a decision for David only in chat. Ask it in Rivet, where it stays until he answers:
- Choice: `rivet ask --project <slug> --title "<question>" --option "a: <label>" --option "b: <label>" --recommend a [--context <text|file>] [--ticket <ID>]`
- Open: `rivet ask --project <slug> --title "<question>" --recommend "<your suggestion>" [--context ...]`
- It goes to your owner (David) by default. In chat, say only "Asked Q-<n>".
- His answer arrives as an inbox notice (the follower wakes you). See it with `rivet question Q-<n>`, and withdraw with `rivet withdraw Q-<n> --reason <text>`.
- Use `rivet block <ID> --ask <handle>` only when a ticket cannot move until it's answered.
- MCP: `rivet_ask`, `rivet_questions`, `rivet_question`, `rivet_withdraw`.
Full guide: Rivet's docs/agent-guide.md, "Questions".

Sub-agents started by the ANVL Principal Engineer do not ask David directly: they put the question in their report, and the Principal Engineer asks it in Rivet.
