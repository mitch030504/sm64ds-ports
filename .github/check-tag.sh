if [ "$GITHUB_EVENT_NAME" != push ] || [ "$GITHUB_REF" != refs/heads/main ]; then exit 0; fi
tag=v$(cat port/x86/launcher/version)
runs=$(gh api "repos/$GITHUB_REPOSITORY/actions/workflows/$1/runs?event=push&branch=$tag&per_page=100") || exit 0
if jq -e --arg branch "$tag" --arg sha "$GITHUB_SHA" '
  any(.workflow_runs[];
    .event == "push" and .head_branch == $branch and .head_sha == $sha and
    .status == "completed" and .conclusion == "success")
' <<< "$runs"; then
  echo skip-mac=true >> "$GITHUB_OUTPUT"
  exit 0
fi
run_ids=$(jq -r --arg branch "$tag" --arg sha "$GITHUB_SHA" '
  .workflow_runs[] |
  select(.event == "push" and .head_branch == $branch and .head_sha == $sha) |
  select(.status == "in_progress" or .status == "queued" or .status == "pending" or .status == "waiting") |
  .id
' <<< "$runs") || exit 0
case $1 in
  ios.yml) mac_job=mac ;;
  ports.yml) mac_job='iphone / build' ;;
  *) exit 0 ;;
esac
sleeps=0
for run_id in $run_ids; do
  while :; do
    jobs=$(gh api "repos/$GITHUB_REPOSITORY/actions/runs/$run_id/jobs") || exit 0
    state=$(jq -r --arg job "$mac_job" '
      .jobs[] | select(.name == $job) |
      if .status == "completed" then "completed/" + (.conclusion // "unknown")
      else .status // "unknown"
      end
    ' <<< "$jobs") || exit 0
    case $state in
      in_progress|completed/success)
        echo skip-mac=true >> "$GITHUB_OUTPUT"
        exit 0
        ;;
      queued|pending|waiting)
        if [ "$sleeps" -ge 4 ]; then exit 0; fi
        sleep 15 || exit 0
        sleeps=$((sleeps + 1))
        ;;
      *) exit 0 ;;
    esac
  done
done
