if [ "$GITHUB_EVENT_NAME" != push ] || [ "$GITHUB_REF" != refs/heads/main ]; then exit 0; fi
tag=v$(cat port/x86/launcher/version)
case $1 in
  ios.yml) mac_job=mac; artifact=trial ;;
  ports.yml) mac_job='iphone / build'; artifact=iphone ;;
  *) exit 0 ;;
esac
runs=$(gh api "repos/$GITHUB_REPOSITORY/actions/workflows/$1/runs?event=push&branch=$tag&per_page=100") || exit 0
success_ids=$(jq -r --arg branch "$tag" --arg sha "$GITHUB_SHA" '
  .workflow_runs[] |
  select(.event == "push" and .head_branch == $branch and .head_sha == $sha) |
  select(.status == "completed" and .conclusion == "success") |
  .id
' <<< "$runs") || exit 0
artifact_available() {
  local run_id=$1 response
  response=$(gh api "repos/$GITHUB_REPOSITORY/actions/runs/$run_id/artifacts?per_page=100") || return 2
  # An unsuccessful lookup must not suppress a needed build. A valid response
  # with no usable artifact, on the other hand, must not suppress it either.
  jq -e '(.artifacts | type) == "array"' <<< "$response" > /dev/null || return 2
  jq -e --arg artifact "$artifact" '
    any(.artifacts[]; .name == $artifact and .expired == false)
  ' <<< "$response" > /dev/null
}
for run_id in $success_ids; do
  if artifact_available "$run_id"; then
    echo skip-mac=true >> "$GITHUB_OUTPUT"
    exit 0
  else
    case $? in 2) exit 0 ;; esac
  fi
done
run_ids=$(jq -r --arg branch "$tag" --arg sha "$GITHUB_SHA" '
  .workflow_runs[] |
  select(.event == "push" and .head_branch == $branch and .head_sha == $sha) |
  select(.status == "in_progress" or .status == "queued" or .status == "pending" or .status == "waiting") |
  .id
' <<< "$runs") || exit 0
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
      in_progress)
        echo skip-mac=true >> "$GITHUB_OUTPUT"
        exit 0
        ;;
      completed/success)
        if artifact_available "$run_id"; then
          echo skip-mac=true >> "$GITHUB_OUTPUT"
        fi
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
