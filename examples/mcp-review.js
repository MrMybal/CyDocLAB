// Body for cy_tools_execute({code: ...}); executed inside CyDocLab, not Node.js.
const docs = await tools.call('document.list', {});
const reviews = [];
for (const doc of docs.documents) {
  if (doc.format !== 'pdf') continue;
  const report = await tools.call('pdf.inspect', {document: doc.id});
  const info = await tools.call('document.info', {document: doc.id});
  reviews.push({name: info.name, sha256: info.sha256,
    complete: report.revision_history_complete && report.indicator_search_complete,
    findings: report.findings, warnings: report.warnings});
}
return reviews;
