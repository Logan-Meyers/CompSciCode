# CptS 422 HW4: k6 Performance Testing Conversation

Attached files are noted by name; their full contents are not reproduced here.

---

## You

Let's work on some CPTS 422 homework involving k6 and performance testing a public website. Attached is my working folder, where you can see the examples from in class and my current `hw4-customer.js` file which is based on the `04-lifecycle.js` file. The first step is setting up the options and performance profile for the tests. What is an example of how setting up options for profile and thresholds would look?

The rules for this session: NO editing files, NO running tests, ONLY answer my questions and coach me on settings these up. You may view files, read-only. When we get to debugging, suggest things I can try but let me figure them out.

## Claude

I'll take a read-only look at your folder first so the example fits what you've got.

Here's an example. The numbers are placeholders, so swap in whatever your assignment requires.

```javascript
export const options = {
  // Profile: how the VU count changes over time
  stages: [
    { duration: '30s', target: 5 }, // ramp up
    { duration: '1m', target: 5 },  // hold (steady load)
    { duration: '30s', target: 0 }, // ramp down
  ],

  // Thresholds: pass/fail rules for the whole run
  thresholds: {
    http_req_duration: ['p(95)<500'], // latency in ms
    http_req_failed: ['rate<0.01'],   // error rate
    checks: ['rate>0.99'],            // check pass rate

    // Optional: limit just one group, using a tag filter
    'http_req_duration{group:::recommend}': ['p(95)<800'],
  },
};
```

**Applying it to your file**
- `stages` takes the place of your current `vus` and `duration`. Pick one approach, not both.
- You only have the `checks` threshold right now, so latency and error rate can't fail the run yet. `03-thresholds.js` is your closest reference.
- The group filter has three colons (`group:::rate`), and the name must match your `group()` call exactly.
- The global `http_req_duration` also counts the requests in `setup()` and `teardown()`. Per-group thresholds leave those out.
- QuickPizza is shared, so keep the VU count small.

**Choosing a profile**

| Type | Shape | Question it answers |
|---|---|---|
| Smoke | 1 VU, very short | Does the script work? |
| Average load | ramp, hold, ramp down | Is normal traffic OK? |
| Stress | same shape, higher target | What happens above normal? |
| Spike | sharp jump, quick drop | Can it survive a surge? |
| Soak | moderate load, long hold | Does it degrade over time? |

Your header comment also still says `04-lifecycle.js` in the run command, so fix that before you submit.

**Further reading**
- [k6 thresholds](https://grafana.com/docs/k6/latest/using-k6/thresholds/)
- [k6 options reference](https://grafana.com/docs/k6/latest/using-k6/k6-options/reference/)
- [k6 test types](https://grafana.com/docs/k6/latest/testing-guides/test-types/)

What does the assignment ask for in terms of profile and limits? And are you staying on QuickPizza or testing a different site? I didn't see a spec in the folder, so paste it if you want help matching it.

---

## You

We're staying on quick pizza. The assignment says we need to change from logging in once and every VU having that same token, to having one account per user. The instructions say "every VU is its own customer: the first time a VU runs the default function, it registers a fresh user, logs in, and keeps the token for all its later iterations (the `loggedIn` pattern from class, keeping the token in init code). Usernames must be unique across VUs and runs, and at most 32 characters". So, based on my understanding, The setup function shouldn't do any of the logging in like it does right now, and instead the default function should do everything the setup does. Then, it goes and does the groups. Does that sound right?

## Claude

Yes, you've got it. A few details to get right:

- **Where the token lives:** declare it at the top level (init code), outside any function. Each VU gets its own copy of those variables, and they persist across its iterations.
- **Only once per VU:** "default does everything setup did" needs a guard, so register and login are skipped after the first success. That's the `loggedIn` part. Think about *when* you flip it: what should happen if login fails?
- **Return value:** `default` no longer gets the token from `data`. Your `authHeaders` needs to read your VU-level variable instead.
- **Unique usernames:** `Date.now()` alone isn't enough anymore, since two VUs can hit the same millisecond. k6 has a built-in variable that identifies the VU. Count your characters against the 32 limit.
- **`setup()`:** if nothing else needs it, you can remove it.

**The catch: `teardown()`.** It runs in its own context and can't see any VU's token variable. Your current `data.token` cleanup will break once `setup()` stops returning it. Does the assignment say anything about cleanup? That decides how to handle it.

Try writing the guard yourself and paste it here if you want a second pair of eyes.

**Further reading**
- [k6 test lifecycle](https://grafana.com/docs/k6/latest/using-k6/test-lifecycle/) (init vs. VU code vs. teardown)
- [k6 execution context variables](https://grafana.com/docs/k6/latest/using-k6/execution-context-variables/) (identifying the VU)

---

## You

I want to make sure I'm understanding this right: 

* init is called ONCE PER VU (virtual user) starting up 
* setup is called ONCE during the ENTIRE k6 run
* default is called once per iteration for a VU
* teardown is called ONCE during the ENTIRE k6 run


So, setup() and teardown() can do nothing as long as I make sure I clean up the reviews at the end of the main default function. In that default function, I need to login if not logged in, and use a token stored in a variable probably in the init area, and then go along with all of the api requests

## Claude

Yes, that's right, with a couple of refinements:

- **Init** runs at least once per VU. k6 also runs it a few extra times (e.g. to read `options`), so don't make HTTP requests there. k6 won't allow it anyway.
- **setup / teardown** can be removed entirely if they have nothing to do.
- **Default** order: log in if there's no token yet, recommend, rate, then delete ratings.

Things to keep in mind with per-iteration cleanup:

- The DELETE now runs every iteration, so it counts toward your overall latency and error thresholds. Give it a `check` too, and consider its own group so you can see it separately.
- If an iteration gets cut off when the test ends or ramps down, that VU's last rating could be left behind. k6's `gracefulStop` and `gracefulRampDown` settings make this less likely.
- Check that the assignment doesn't require `teardown()` or say where cleanup should happen.

---

## You

The first group needs to do this:
browse menu: list the toppings and the tools. Check the status of both, and that each list is not empty. Keep one tool name from the list for the next group.
So I'm thinking a variable for the tool, I send a GET req to get the ingredients and check to make sure a) it went through successfully, and b) the list is not empty. Same thing for tools, and then set the variable to one of the items, like the first. Is this kind of flow how any group would formatted?

## Claude

Yes, that's the usual shape for a group: **request → check → pull out what you need later**. Your plan works.

Generic pattern, with made-up names:

```javascript
let keptValue; // in default, outside the group, so later groups can see it

group('step name', () => {
  const res = http.get(`${BASE_URL}/some/path`, authHeaders);
  check(res, {
    'list status is 200': (r) => r.status === 200,
    'list is not empty': (r) => r.json('items').length > 0,
  });
  keptValue = res.json('items.0');
});
```

- **Scope:** declare the tool variable like `pizzaId` is now. It only needs to last one iteration, unlike the token.
- **Two requests:** toppings and tools each get their own status and non-empty checks, with distinct check names so you can tell which failed.
- **Group name:** if the assignment says "browse menu", use that exact string, especially if you add a threshold on it.
- **Response shape:** don't guess the JSON keys. `console.log(res.body)` once with 1 VU and see. I believe toppings sit under the ingredients endpoint with a type in the path, but verify in the QuickPizza API docs.
- **Which tool:** the first is fine unless the assignment says random.

**Something to think about:** if a request fails and the body isn't what you expect, what does `r.json('items').length` do? Look into optional chaining (`?.`) if it bites you.

**Further reading**
- [k6 checks](https://grafana.com/docs/k6/latest/using-k6/checks/)
- [k6 `Response.json()`](https://grafana.com/docs/k6/latest/javascript-api/k6-http/response/response-json/)
- [QuickPizza source](https://github.com/grafana/quickpizza) (for endpoint details)

---

## You

Okay, I've put together the first group. Please check the file and confirm it looks about right

## Claude

Looks right. The group follows the flow, the `loggedIn` guard works, and setting it from `check()`'s return value is a nice touch. Your usernames are well under 32 characters.

**Worth fixing (try these yourself)**
1. **Failed login (lines 73–75):** the iteration carries on with an undefined token, so every later request fails too. What could `default` do right after `login()` if `loggedIn` is still false? Consider a short pause there so a failing VU doesn't hammer the site.
2. **Bad responses (lines 87, 93, 96):** if a request returns an error page or no `ingredients`/`tools` key, these can throw instead of just failing the check. This is where `?.` helps, though non-JSON bodies are a separate case to test.

**Cleanup**
- Lines 4, 63–64 and 70 have stale comments (`data` isn't passed into your `default` anymore).
- The empty `setup()` and `teardown()` can be deleted unless the assignment wants them. Line 5 would then need updating.

**Verify when you run it**
I haven't run anything, so the endpoints and JSON keys are unconfirmed. Try 1 VU for one iteration (`k6 run --vus 1 --iterations 1 hw4-customer.js`). Check that your `stages` don't override those flags in the summary header, and comment them out if needed. Then `console.log(tool)` to confirm you got a real tool name.

What does the second group need to do?

---

## You

Would something like this work immediately after the first not logged in if?

```javascript
  // fix a failed login by sleeping and restarting in another run
  if (!loggedIn) {
    sleep(1);
    return;
  }
```

## Claude

Yes, that works. Put it right after the `if (!loggedIn) { login(); }` block. `return` ends only this iteration, and the VU starts a new one where `loggedIn` is still false, so it tries again with a fresh username.

The failed check still counts against your `checks` threshold, so the failure won't be hidden. I'd just reword the comment, since it retries on the *next iteration* rather than restarting anything: `// login failed: pause, then retry next iteration`.

---

## You

*Attached: `02-recommend.js`*

Perfect! I tested it and it worked with results I think are what are expected. The last thing is the spike test. Attached is the example from class. This is the flow:
Each iteration asks for a vegetarian pizza with the anonymous token from class (`token abcdef0123456789`), checks the status and that the pizza is vegetarian, then sleeps for 1 s. No login is needed.
Looking at it, I think we can keep everything the same or similar, except for the stages, the mustBeVegetarian, and a couple other things. Am I correct?

## Claude

Yes, you're right. The token, headers and `sleep(1)` already match.

**What changes**
- **Options:** replace `vus` and `duration` with spike-shaped `stages` (low load, sharp jump, short hold, sharp drop, brief recovery). Use the assignment's numbers.
- **Thresholds:** this file has none, so add whatever the spike test requires.
- **Body:** set `mustBeVegetarian: true`.
- **Check:** replace or supplement "a pizza came back" with one confirming the pizza really is vegetarian. Sending `true` in the request doesn't prove what you got back.
- **Header comment:** update the filename, run command and description.

**Things to figure out**
- **Where's the vegetarian flag?** Log `res.body` once with 1 VU and look for it. Don't assume the key name.
- **Other restrictions:** the flow you quoted only mentions vegetarian. The 500 calorie limit, exclusions and topping counts could be kept or trimmed, so check whether the assignment specifies a body. Tight restrictions might also affect whether a pizza comes back.
- **Failures under the spike:** if you get a non-JSON error response, `r.json(...)` can throw, the same issue as in your menu group.

When reading the results, look at p(95), `http_req_failed` and `checks`. The end summary covers the whole run, so it won't separate the spike from the recovery.

---

## You

Okay, so to make it more robust and accurate, I need better checks. We just need to check bodies only after the status check passed, so do we add some kind of function to check if a an object is actually json after our current checks?

## Claude

You don't need a separate step *after* the current checks. `check()` returns `true` or `false`, so split it into two: status first, then body only if status passed. You already use that return value for `loggedIn`.

```javascript
const ok = check(res, { 'status is 200': (r) => r.status === 200 });

if (ok) {
  check(res, { /* body checks here */ });
}
```

A 200 can still carry a non-JSON body (an HTML error page, say), and `res.json()` throws on that. If you want to cover it, write a small helper that:

1. tries `res.json()` inside `try`/`catch`
2. returns the parsed object, or `null` if parsing failed

Your body checks can then use that result with `?.`, so `null` or a missing key fails the check instead of crashing. It also saves re-parsing in every check.

**Watch out for**
- **Failures still count:** a skipped body check isn't recorded, but the failed status check is.
- **Values you keep:** `tool` and `pizzaId` come from these bodies. Decide what happens to later groups if you never got one.
- **Empty responses:** your DELETE returns 204 with no body, so only check its status.

Try writing the helper and I'll look it over.

---

## You

*Attached: `hw4-customer.js`, `hw4-spike.js`*

Gotcha. I've run all of the `.json()` calls through a helper and used the `.?` to check if it's null. How do both look?

## Claude

Both look good. The spike stages match their comments, and the thresholds match what you wrote in the comment above them.

**`hw4-customer.js`: worth a look**
1. **Missing values:** suppose group 2 fails and `ratingId` ends up undefined. Trace groups 4–6. Which URL gets requested, and could `deleted rating is gone` (line 184) pass without anything being deleted?
2. **Missing tool:** what does line 120 actually send if `tool` is undefined? Try `console.log(body)` with it forced to undefined.
3. **Empty list:** after the delete, check what `ratings` looks like with nothing in it. If it's `[]`, you're fine. If it's `null` or absent, line 184 fails even though the delete worked. A passing run already rules this out.
4. **Pacing:** there's no `sleep` after group 6, so the next iteration starts immediately. Check whether the assignment wants one.
5. **Status gating:** body checks still run when the status check fails. They no longer crash, but one bad response counts as multiple failed checks. Split them only if you or the assignment care.

**Small cleanup**
- `checkJson` parses rather than checks, so `parseJson` would be clearer.
- Lines 3–5 and 77 and the `data` parameter on line 190 are still stale.

**`hw4-spike.js`**
No bugs that I can see. The only question is whether the assignment wants the calorie, ingredient, tool and topping restrictions, since the flow you quoted only mentions vegetarian. Extra restrictions are also extra ways for a request to fail that your check doesn't test for.

I haven't run either one. How did the thresholds come out when you did?

---

## You

Okay, I'm good with where the code is at. Please make our entire conversation into a markdown format
