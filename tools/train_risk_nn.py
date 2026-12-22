import math
import os
import random
import sys

INPUT_COUNT = 16
HIDDEN_COUNT = 16
SEED = 1
EPOCHS = 20000
LEARNING_RATE = 0.01

KIND_FEATURES = [0, 1, 2, 3, 4, 13, 14, 15]


def clamp_score(value):
    if value < 1:
        return 1
    if value > 10:
        return 10
    return value


def enumerate_features():
    samples = []
    for kind in range(8):
        for from_input in range(2):
            for loop_depth in range(4):
                in_loop = 1 if loop_depth > 0 else 0
                for in_if in range(2):
                    for known_safe in range(2):
                        for known_unsafe in range(2):
                            if known_safe and known_unsafe:
                                continue
                            for direct_guard in range(2):
                                for precondition in range(2):
                                    values = [0] * INPUT_COUNT
                                    values[KIND_FEATURES[kind]] = 1
                                    values[5] = from_input
                                    values[6] = in_loop
                                    values[7] = loop_depth
                                    values[8] = in_if
                                    values[9] = known_safe
                                    values[10] = known_unsafe
                                    values[11] = direct_guard
                                    values[12] = precondition
                                    samples.append(values)
    return samples


def teacher_raw(values):
    kind = -1
    for index, feature in enumerate(KIND_FEATURES):
        if values[feature] == 1:
            kind = index
            break
    context = values[7] + values[8]
    known_safe = values[9]
    known_unsafe = values[10]
    if kind == 0 or kind == 1 or kind == 2:
        base = 6 if kind != 2 else 8
        hazard = 1 - 6 * known_safe + 2 * known_unsafe
        return base + hazard + context
    if kind == 3:
        if values[12] == 1:
            call_adjustment = -1 if values[11] == 1 else 1
        else:
            call_adjustment = 0
        return 4 + call_adjustment + context
    if kind == 4:
        return 3 + context
    if kind == 5:
        base = 4
    elif kind == 6:
        base = 3
    else:
        base = 5
    hazard = 1 - 2 * known_safe + 2 * known_unsafe
    input_adjustment = 2 * values[5]
    return base + hazard + input_adjustment + context


def teacher_score(values):
    return clamp_score(teacher_raw(values))


def forward(values, weights):
    hidden = [0.0] * HIDDEN_COUNT
    for h in range(HIDDEN_COUNT):
        total = weights["hb"][h]
        row = weights["iw"][h]
        for i in range(INPUT_COUNT):
            if values[i]:
                total += row[i] * values[i]
        hidden[h] = total if total > 0.0 else 0.0
    output = weights["ob"]
    for h in range(HIDDEN_COUNT):
        output += weights["ow"][h] * hidden[h]
    return hidden, output


def predict_score(output):
    rounded = math.floor(output + 0.5)
    return clamp_score(rounded)


def init_weights():
    rng = random.Random(SEED)
    scale_in = math.sqrt(2.0 / INPUT_COUNT)
    scale_out = math.sqrt(1.0 / HIDDEN_COUNT)
    return {
        "iw": [[rng.uniform(-scale_in, scale_in) for _ in range(INPUT_COUNT)] for _ in range(HIDDEN_COUNT)],
        "hb": [0.0] * HIDDEN_COUNT,
        "ow": [rng.uniform(-scale_out, scale_out) for _ in range(HIDDEN_COUNT)],
        "ob": 0.0,
    }


def init_zeros():
    return {
        "iw": [[0.0] * INPUT_COUNT for _ in range(HIDDEN_COUNT)],
        "hb": [0.0] * HIDDEN_COUNT,
        "ow": [0.0] * HIDDEN_COUNT,
        "ob": 0.0,
    }


def train():
    raw_samples = enumerate_features()
    sparse_samples = [
        ([(i, value) for i, value in enumerate(values) if value], float(teacher_raw(values)))
        for values in raw_samples
    ]
    weights = init_weights()
    first_moment = init_zeros()
    second_moment = init_zeros()
    beta1 = 0.9
    beta2 = 0.999
    epsilon = 1e-8
    count = len(raw_samples)
    hidden = [0.0] * HIDDEN_COUNT
    iw = weights["iw"]
    hb = weights["hb"]
    ow = weights["ow"]
    first_iw = first_moment["iw"]
    first_hb = first_moment["hb"]
    first_ow = first_moment["ow"]
    second_iw = second_moment["iw"]
    second_hb = second_moment["hb"]
    second_ow = second_moment["ow"]
    for epoch in range(1, EPOCHS + 1):
        grads_iw = [[0.0] * INPUT_COUNT for _ in range(HIDDEN_COUNT)]
        grads_hb = [0.0] * HIDDEN_COUNT
        grads_ow = [0.0] * HIDDEN_COUNT
        grads_ob = 0.0
        loss = 0.0
        inv_count_2 = 2.0 / count
        for pairs, target in sparse_samples:
            output = weights["ob"]
            for h in range(HIDDEN_COUNT):
                row = iw[h]
                total = hb[h]
                for i, value in pairs:
                    total += row[i] * value
                if total > 0.0:
                    hidden[h] = total
                    output += ow[h] * total
                else:
                    hidden[h] = 0.0
            error = output - target
            loss += error * error
            d_output = inv_count_2 * error
            grads_ob += d_output
            for h in range(HIDDEN_COUNT):
                hidden_value = hidden[h]
                if hidden_value > 0.0:
                    grads_ow[h] += d_output * hidden_value
                    d_hidden = d_output * ow[h]
                    grads_hb[h] += d_hidden
                    row = grads_iw[h]
                    for i, value in pairs:
                        row[i] += d_hidden * value
        loss /= count
        correction1 = 1.0 - beta1 ** epoch
        correction2 = 1.0 - beta2 ** epoch
        for h in range(HIDDEN_COUNT):
            row = iw[h]
            moment_row = first_iw[h]
            velocity_row = second_iw[h]
            grad_row = grads_iw[h]
            for i in range(INPUT_COUNT):
                g = grad_row[i]
                moment = beta1 * moment_row[i] + 0.1 * g
                velocity = beta2 * velocity_row[i] + 0.001 * g * g
                moment_row[i] = moment
                velocity_row[i] = velocity
                row[i] -= LEARNING_RATE * (moment / correction1) / (math.sqrt(velocity / correction2) + epsilon)
            g = grads_hb[h]
            moment = beta1 * first_hb[h] + 0.1 * g
            velocity = beta2 * second_hb[h] + 0.001 * g * g
            first_hb[h] = moment
            second_hb[h] = velocity
            hb[h] -= LEARNING_RATE * (moment / correction1) / (math.sqrt(velocity / correction2) + epsilon)
            g = grads_ow[h]
            moment = beta1 * first_ow[h] + 0.1 * g
            velocity = beta2 * second_ow[h] + 0.001 * g * g
            first_ow[h] = moment
            second_ow[h] = velocity
            ow[h] -= LEARNING_RATE * (moment / correction1) / (math.sqrt(velocity / correction2) + epsilon)
        g = grads_ob
        moment = beta1 * first_moment["ob"] + 0.1 * g
        velocity = beta2 * second_moment["ob"] + 0.001 * g * g
        first_moment["ob"] = moment
        second_moment["ob"] = velocity
        weights["ob"] -= LEARNING_RATE * (moment / correction1) / (math.sqrt(velocity / correction2) + epsilon)
        if epoch == 1 or epoch % 500 == 0:
            mismatches = 0
            max_error = 0.0
            for values in raw_samples:
                _, output = forward(values, weights)
                if predict_score(output) != teacher_score(values):
                    mismatches += 1
                max_error = max(max_error, abs(output - teacher_raw(values)))
            print("epoch=%d loss=%.8f max_error=%.6f mismatches=%d" % (epoch, loss, max_error, mismatches), file=sys.stderr)
            if mismatches == 0 and max_error < 0.05:
                break
    return weights


def format_number(value):
    if value == 0.0:
        return "0.0"
    text = "%.10g" % value
    if "." not in text and "e" not in text and "E" not in text:
        text += ".0"
    return text


def write_header(weights, path):
    lines = []
    lines.append("#pragma once")
    lines.append("")
    lines.append("#include \"risk_nn.hpp\"")
    lines.append("")
    lines.append("namespace raha {")
    lines.append("")
    lines.append("inline const RiskNnWeights& embeddedRiskNnWeights() {")
    lines.append("    static const RiskNnWeights weights = {")
    lines.append("        {{")
    for h in range(HIDDEN_COUNT):
        row = ", ".join(format_number(v) for v in weights["iw"][h])
        comma = "," if h + 1 < HIDDEN_COUNT else ""
        lines.append("            {" + row + "}" + comma)
    lines.append("        }},")
    lines.append("        {" + ", ".join(format_number(v) for v in weights["hb"]) + "},")
    lines.append("        {" + ", ".join(format_number(v) for v in weights["ow"]) + "},")
    lines.append("        " + format_number(weights["ob"]))
    lines.append("    };")
    lines.append("    return weights;")
    lines.append("}")
    lines.append("")
    lines.append("}")
    lines.append("")
    with open(path, "w", encoding="ascii", newline="\n") as handle:
        handle.write("\n".join(lines))


def main():
    default_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "risk_nn_weights.hpp")
    path = sys.argv[1] if len(sys.argv) > 1 else default_path
    weights = train()
    samples = enumerate_features()
    mismatches = []
    for values in samples:
        _, output = forward(values, weights)
        if predict_score(output) != teacher_score(values):
            mismatches.append((values, output, teacher_score(values)))
    if mismatches:
        print("distillation failed: %d mismatches" % len(mismatches), file=sys.stderr)
        for item in mismatches[:10]:
            print(item, file=sys.stderr)
        sys.exit(1)
    write_header(weights, path)
    print("wrote %s for %d feature vectors" % (path, len(samples)))


if __name__ == "__main__":
    main()
